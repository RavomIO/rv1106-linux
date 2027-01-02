#!/bin/sh
# Power profiling and reversible quiet-mode helper for IDO-EVB1106-V1 (RV1106).
#
# Guardrails:
# - Never touches internal SOM PMIC bus I2C1_M0 (GPIO0_A5/A6, 0x6C/0x6D) or /dev/i2c-1.
# - Never touches PWM0 (GPIO1_A2) or pwm0 sysfs controls.
# - Never stops sshd, adbd, or eth0.
# - All state-changing modes default to dry-run; pass --apply explicitly to execute.
# - Reports N/A for unavailable sysfs nodes instead of fabricating zero values.

set -eu

MODE="status"
INTERVAL=1
COUNT=10
OUT_FILE=""
APPLY=0
INCLUDE_LTE_WIFI_PWR=0
FORCE_IFACE=0
STATE_FILE="/tmp/rv1106-power-profile.state"
USB_MODE_FILE="/sys/kernel/debug/usb/ffb00000.usb/mode"
WIFI_INIT="/etc/init.d/S60wifi_init"

usage()
{
	cat <<'EOF'
Usage: power-profile.sh [options]

Modes:
  --mode status             Read-only snapshot of CPU/thermal/USB/wireless/PWM/I2C/V4L2/LED/hwmon
  --mode sample             Log periodic CSV samples (CPU, thermal, load, mem, net/V4L2, hwmon)
  --mode dry-run            Show exact reversible quiet-mode actions without changing system state
  --mode quiet-wifi-off     Disable non-essential radio/LEDs (dry-run unless --apply is passed)
  --mode restore            Restore prior quiet-mode changes (dry-run unless --apply is passed)

Options:
  --interval <sec>          Sampling interval in seconds for --mode sample (default: 1)
  --count <n>               Number of samples for --mode sample (default: 10)
  --out <csv>               Output CSV path for --mode sample (default: stdout)
  --apply                   Execute state-changing actions in quiet-wifi-off / restore
  --include-lte-wifi-pwr    Also toggle gpio-led lte_wifi_pwr (GPIO4_C1) in quiet-wifi-off/restore
  --force-iface             Allow wlan0 down even if SSH_CONNECTION appears routed via wlan0
  --state-file <path>       Path used to save/restore prior LED state (default: /tmp/rv1106-power-profile.state)
  -h, --help                Show this help text

Safety guardrails (always enforced):
  - Never accesses I2C1_M0 (0x6C/0x6D, internal SOM PMIC) or PWM0 (GPIO1_A2).
  - Never stops sshd, adbd, or eth0.
  - Missing sysfs nodes are printed as N/A (never fabricated as 0).
EOF
}

die()
{
	printf 'ERROR: %s\n' "$*" >&2
	exit 1
}

read_first_line()
{
	path="$1"
	if [ -r "$path" ]; then
		val=$(head -n 1 "$path" 2>/dev/null | tr -d '\r' || true)
		if [ -n "$val" ]; then
			printf '%s' "$val"
			return 0
		fi
	fi
	printf 'N/A'
}

read_trigger_active()
{
	path="$1"
	if [ -r "$path" ]; then
		raw=$(cat "$path" 2>/dev/null || true)
		active=$(printf '%s\n' "$raw" | sed -n 's/.*\[\([^]]*\)\].*/\1/p' | head -n 1)
		if [ -n "$active" ]; then
			printf '%s' "$active"
			return 0
		fi
		raw=$(printf '%s' "$raw" | tr -d '\r\n')
		if [ -n "$raw" ]; then
			printf '%s' "$raw"
			return 0
		fi
	fi
	printf 'N/A'
}

is_pos_int()
{
	case "$1" in
		''|*[!0-9]*) return 1 ;;
		0) return 1 ;;
		*) return 0 ;;
	esac
}

get_usb_mode()
{
	if [ -r "$USB_MODE_FILE" ]; then
		val=$(tr -d ' \r\n' < "$USB_MODE_FILE" 2>/dev/null || true)
		if [ -n "$val" ]; then
			printf '%s' "$val"
			return 0
		fi
	fi
	for d in /sys/bus/usb/devices/usb*; do
		if [ -e "$d" ]; then
			printf 'host'
			return 0
		fi
	done
	printf 'N/A'
}

get_cpu_freq_khz()
{
	for p in \
		/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq \
		/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_cur_freq \
		/sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq; do
		if [ -r "$p" ]; then
			read_first_line "$p"
			return 0
		fi
	done
	printf 'N/A'
}

get_cpu_governor()
{
	for p in \
		/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor \
		/sys/devices/system/cpu/cpufreq/policy0/scaling_governor; do
		if [ -r "$p" ]; then
			read_first_line "$p"
			return 0
		fi
	done
	printf 'N/A'
}

get_cpu_temp_mc()
{
	first_val=""
	for tz in /sys/class/thermal/thermal_zone*; do
		[ -d "$tz" ] || continue
		ttype=$(read_first_line "$tz/type")
		ttemp=$(read_first_line "$tz/temp")
		case "$ttemp" in
			N/A) continue ;;
		esac
		if [ -z "$first_val" ]; then
			first_val="$ttemp"
		fi
		case "$ttype" in
			soc*|cpu*|rockchip*|x86_pkg_temp|Tctl|coretemp*)
				printf '%s' "$ttemp"
				return 0
				;;
		esac
	done
	if [ -n "$first_val" ]; then
		printf '%s' "$first_val"
	else
		printf 'N/A'
	fi
}

get_mem_field_kb()
{
	field="$1"
	if [ -r /proc/meminfo ]; then
		val=$(awk -v k="${field}:" '$1 == k { print $2; exit }' /proc/meminfo 2>/dev/null || true)
		if [ -n "$val" ]; then
			printf '%s' "$val"
			return 0
		fi
	fi
	printf 'N/A'
}

get_load1()
{
	if [ -r /proc/loadavg ]; then
		awk '{ print $1; exit }' /proc/loadavg 2>/dev/null || printf 'N/A'
		return 0
	fi
	printf 'N/A'
}

get_wireless_modules()
{
	if [ -r /proc/modules ]; then
		mods=$(awk '$1 ~ /^(cfg80211|ws73v100_plat|ws73v100|ble_soc|sle_soc|plat_soc|wifi_soc)$/ { printf "%s%s", sep, $1; sep=";" }' /proc/modules 2>/dev/null || true)
		if [ -n "$mods" ]; then
			printf '%s' "$mods"
		else
			printf 'none'
		fi
		return 0
	fi
	printf 'N/A'
}

get_net_state()
{
	iface="$1"
	if [ -r "/sys/class/net/$iface/operstate" ]; then
		read_first_line "/sys/class/net/$iface/operstate"
	else
		printf 'absent'
	fi
}

count_v4l2_devices()
{
	c=0
	for d in /sys/class/video4linux/video*; do
		[ -e "$d" ] && c=$((c + 1))
	done
	printf '%d' "$c"
}

collect_hwmon_summary()
{
	# Outputs 5 tab-separated fields:
	#   primary_name  primary_in_mv  primary_curr_ma  primary_power_uw  all_readings
	# Units follow Linux hwmon sysfs ABI: in*_input=mV, curr*_input=mA, power*_input=uW.
	p_name="N/A"
	p_in="N/A"
	p_curr="N/A"
	p_pow="N/A"
	all=""

	for hm in /sys/class/hwmon/hwmon*; do
		[ -d "$hm" ] || continue
		name=$(read_first_line "$hm/name")
		found_this=0
		hm_in="N/A"
		hm_curr="N/A"
		hm_pow="N/A"

		for f in "$hm"/in*_input "$hm"/curr*_input "$hm"/power*_input; do
			[ -r "$f" ] || continue
			base=$(basename "$f")
			val=$(head -n 1 "$f" 2>/dev/null | tr -d ' \r\n' || true)
			[ -n "$val" ] || continue
			found_this=1
			entry="${name}:${base}=${val}"
			if [ -n "$all" ]; then
				all="${all};${entry}"
			else
				all="$entry"
			fi
			case "$base" in
				in*_input) [ "$hm_in" = "N/A" ] && hm_in="$val" ;;
				curr*_input) [ "$hm_curr" = "N/A" ] && hm_curr="$val" ;;
				power*_input) [ "$hm_pow" = "N/A" ] && hm_pow="$val" ;;
			esac
		done

		if [ "$found_this" -eq 1 ] && [ "$p_name" = "N/A" ]; then
			# Prefer dedicated power monitor sensors (e.g. ina2xx/ina3221) if encountered.
			p_name="$name"
			p_in="$hm_in"
			p_curr="$hm_curr"
			p_pow="$hm_pow"
		elif [ "$found_this" -eq 1 ]; then
			case "$name" in
				ina*|pac*|ltc*|adm*|max*|tps*)
					case "$p_name" in
						ina*|pac*|ltc*|adm*|max*|tps*) ;;
						*)
							p_name="$name"
							p_in="$hm_in"
							p_curr="$hm_curr"
							p_pow="$hm_pow"
							;;
					esac
					;;
			esac
		fi
	done

	[ -n "$all" ] || all="N/A"
	printf '%s\t%s\t%s\t%s\t%s\n' "$p_name" "$p_in" "$p_curr" "$p_pow" "$all"
}

csv_escape()
{
	# Wrap in double quotes only if value contains comma, quote, or semicolon/space edge cases.
	case "$1" in
		*,*|*\"*)
			esc=$(printf '%s' "$1" | sed 's/"/""/g')
			printf '"%s"' "$esc"
			;;
		*)
			printf '%s' "$1"
			;;
	esac
}

is_ssh_over_wlan0()
{
	[ -n "${SSH_CONNECTION:-}" ] || return 1
	peer_ip=$(printf '%s' "$SSH_CONNECTION" | awk '{ print $1 }')
	[ -n "$peer_ip" ] || return 1
	if command -v ip >/dev/null 2>&1; then
		dev=$(ip route get "$peer_ip" 2>/dev/null | awk '{ for (i=1; i<=NF; i++) if ($i=="dev") { print $(i+1); exit } }' || true)
		[ "$dev" = "wlan0" ] && return 0
	fi
	return 1
}

cmd_status()
{
	krel=$(read_first_line /proc/sys/kernel/osrelease)
	if [ -r /proc/device-tree/model ]; then
		model=$(tr -d '\000' < /proc/device-tree/model 2>/dev/null || printf 'N/A')
	else
		model="N/A"
	fi
	tainted=$(read_first_line /proc/sys/kernel/tainted)
	ts=$(date -u '+%Y-%m-%dT%H:%M:%SZ' 2>/dev/null || date)

	printf '=== power-profile status ===\n'
	printf 'timestamp: %s\n' "$ts"
	printf 'kernel: %s\n' "$krel"
	printf 'model: %s\n' "$model"
	printf 'tainted: %s\n' "$tainted"
	printf 'loadavg: %s\n' "$(read_first_line /proc/loadavg)"
	printf 'memory_kb: total=%s available=%s free=%s\n' \
		"$(get_mem_field_kb MemTotal)" \
		"$(get_mem_field_kb MemAvailable)" \
		"$(get_mem_field_kb MemFree)"

	printf '\n[CPU / Frequency]\n'
	found_cpu=0
	for cpudir in /sys/devices/system/cpu/cpu[0-9]*; do
		[ -d "$cpudir/cpufreq" ] || continue
		found_cpu=1
		cname=$(basename "$cpudir")
		printf '  %s: governor=%s cur_khz=%s min_khz=%s max_khz=%s\n' \
			"$cname" \
			"$(read_first_line "$cpudir/cpufreq/scaling_governor")" \
			"$(read_first_line "$cpudir/cpufreq/scaling_cur_freq")" \
			"$(read_first_line "$cpudir/cpufreq/scaling_min_freq")" \
			"$(read_first_line "$cpudir/cpufreq/scaling_max_freq")"
	done
	if [ "$found_cpu" -eq 0 ]; then
		printf '  cpufreq: N/A\n'
	fi

	printf '\n[Thermal Zones]\n'
	found_tz=0
	for tz in /sys/class/thermal/thermal_zone*; do
		[ -d "$tz" ] || continue
		found_tz=1
		printf '  %s: type=%s temp_mc=%s\n' \
			"$(basename "$tz")" \
			"$(read_first_line "$tz/type")" \
			"$(read_first_line "$tz/temp")"
	done
	if [ "$found_tz" -eq 0 ]; then
		printf '  thermal_zones: N/A\n'
	fi

	printf '\n[USB OTG / Wireless / Network]\n'
	printf '  usb_mode_path: %s\n' "$USB_MODE_FILE"
	printf '  usb_mode: %s\n' "$(get_usb_mode)"
	printf '  wireless_modules: %s\n' "$(get_wireless_modules)"
	printf '  wlan0: %s\n' "$(get_net_state wlan0)"
	printf '  eth0: %s\n' "$(get_net_state eth0)"
	if [ -x "$WIFI_INIT" ]; then
		printf '  S60wifi_init: present (%s)\n' "$WIFI_INIT"
	else
		printf '  S60wifi_init: absent\n'
	fi

	printf '\n[PWM / I2C / V4L2 / Audio]\n'
	found_pwm=0
	for p in /sys/class/pwm/pwmchip*; do
		[ -e "$p" ] || continue
		found_pwm=1
		pname=$(basename "$p")
		npwm=$(read_first_line "$p/npwm")
		note=""
		[ "$pname" = "pwmchip0" ] && note=" (note: on RV1106 EVB PWM2_M1 maps to pwmchip0; PWM0 GPIO1_A2 is disabled/protected)"
		printf '  %s: npwm=%s%s\n' "$pname" "$npwm" "$note"
	done
	[ "$found_pwm" -eq 0 ] && printf '  pwm: none/N/A\n'

	found_i2c=0
	for b in /sys/class/i2c-adapter/i2c-*; do
		[ -e "$b" ] || continue
		found_i2c=1
		bname=$(basename "$b")
		aname=$(read_first_line "$b/name")
		guard=""
		[ "$bname" = "i2c-1" ] && guard=" [GUARD: do not probe/touch I2C1_M0 SOM PMIC on RV1106]"
		printf '  %s: %s%s\n' "$bname" "$aname" "$guard"
	done
	[ "$found_i2c" -eq 0 ] && printf '  i2c: none/N/A\n'

	found_v4l=0
	for v in /sys/class/video4linux/video*; do
		[ -e "$v" ] || continue
		found_v4l=1
		printf '  %s: %s\n' "$(basename "$v")" "$(read_first_line "$v/name")"
	done
	[ "$found_v4l" -eq 0 ] && printf '  v4l2: none/N/A\n'

	found_media=0
	for m in /dev/media*; do
		[ -c "$m" ] || continue
		found_media=1
		printf '  media: %s\n' "$m"
	done
	[ "$found_media" -eq 0 ] && printf '  media: none/N/A\n'

	if [ -r /proc/asound/cards ]; then
		acards=$(tr '\n' ' ' < /proc/asound/cards | sed 's/  */ /g')
		printf '  asound_cards: %s\n' "${acards:-none}"
	else
		printf '  asound_cards: N/A\n'
	fi

	printf '\n[GPIO LEDs (RV1106 EVB targets)]\n'
	found_led=0
	for led in work-sys led_spd led_link lte_rst lte_wifi_pwr; do
		ldir="/sys/class/leds/$led"
		if [ -d "$ldir" ]; then
			found_led=1
			printf '  %s: brightness=%s trigger=%s\n' \
				"$led" \
				"$(read_first_line "$ldir/brightness")" \
				"$(read_trigger_active "$ldir/trigger")"
		fi
	done
	if [ "$found_led" -eq 0 ]; then
		printf '  evb_leds: absent (non-RV1106 host or gpio-leds unavailable)\n'
	fi

	printf '\n[hwmon Power/Current/Voltage Sensors]\n'
	hm_line=$(collect_hwmon_summary)
	hm_name=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $1 }')
	hm_in=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $2 }')
	hm_curr=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $3 }')
	hm_pow=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $4 }')
	hm_all=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $5 }')
	printf '  primary: name=%s in_mv=%s curr_ma=%s power_uw=%s\n' "$hm_name" "$hm_in" "$hm_curr" "$hm_pow"
	printf '  all: %s\n' "$hm_all"
	printf '  note: if no INA219/hwmon power sensor is wired, use external meter/USB power meter and record in docs/power-budget-template.md\n'
}

emit_sample_row()
{
	ts=$(date -u '+%Y-%m-%dT%H:%M:%SZ' 2>/dev/null || date)
	temp=$(get_cpu_temp_mc)
	freq=$(get_cpu_freq_khz)
	gov=$(get_cpu_governor)
	load1=$(get_load1)
	mem_tot=$(get_mem_field_kb MemTotal)
	mem_av=$(get_mem_field_kb MemAvailable)
	usb=$(get_usb_mode)
	wmods=$(get_wireless_modules)
	wlan=$(get_net_state wlan0)
	eth=$(get_net_state eth0)
	v4l_cnt=$(count_v4l2_devices)
	led_ws=$(read_first_line /sys/class/leds/work-sys/brightness)
	led_pwr=$(read_first_line /sys/class/leds/lte_wifi_pwr/brightness)

	hm_line=$(collect_hwmon_summary)
	hm_name=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $1 }')
	hm_in=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $2 }')
	hm_curr=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $3 }')
	hm_pow=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $4 }')
	hm_all=$(printf '%s' "$hm_line" | awk -F '\t' '{ print $5 }')

	printf '%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\n' \
		"$(csv_escape "$ts")" \
		"$(csv_escape "$temp")" \
		"$(csv_escape "$freq")" \
		"$(csv_escape "$gov")" \
		"$(csv_escape "$load1")" \
		"$(csv_escape "$mem_tot")" \
		"$(csv_escape "$mem_av")" \
		"$(csv_escape "$usb")" \
		"$(csv_escape "$wmods")" \
		"$(csv_escape "$wlan")" \
		"$(csv_escape "$eth")" \
		"$(csv_escape "$v4l_cnt")" \
		"$(csv_escape "$led_ws")" \
		"$(csv_escape "$led_pwr")" \
		"$(csv_escape "$hm_name")" \
		"$(csv_escape "$hm_in")" \
		"$(csv_escape "$hm_curr")" \
		"$(csv_escape "$hm_pow")" \
		"$(csv_escape "$hm_all")"
}

cmd_sample()
{
	is_pos_int "$INTERVAL" || die "--interval must be a positive integer (got '$INTERVAL')"
	is_pos_int "$COUNT" || die "--count must be a positive integer (got '$COUNT')"

	header="timestamp,cpu_temp_mc,cpu_freq_khz,cpu_governor,load1,mem_total_kb,mem_avail_kb,usb_mode,wifi_modules,wlan0_state,eth0_state,v4l2_count,led_work_sys,led_lte_wifi_pwr,hwmon_name,hwmon_in_mv,hwmon_curr_ma,hwmon_power_uw,hwmon_all"

	if [ -n "$OUT_FILE" ]; then
		out_dir=$(dirname "$OUT_FILE")
		mkdir -p "$out_dir" || die "Cannot create output directory: $out_dir"
		printf '%s\n' "$header" > "$OUT_FILE" || die "Cannot write output file: $OUT_FILE"
		i=1
		while [ "$i" -le "$COUNT" ]; do
			emit_sample_row >> "$OUT_FILE"
			[ "$i" -lt "$COUNT" ] && sleep "$INTERVAL"
			i=$((i + 1))
		done
		printf 'Wrote %d sample(s) to %s (interval=%ss)\n' "$COUNT" "$OUT_FILE" "$INTERVAL"
	else
		printf '%s\n' "$header"
		i=1
		while [ "$i" -le "$COUNT" ]; do
			emit_sample_row
			[ "$i" -lt "$COUNT" ] && sleep "$INTERVAL"
			i=$((i + 1))
		done
	fi
}

print_quiet_plan()
{
	cat <<EOF
=== quiet-wifi-off plan (reversible) ===
Guardrails enforced:
  - Protected (NEVER touched): I2C1_M0 (GPIO0_A5/A6, 0x6C/0x6D, internal PMIC), PWM0 (GPIO1_A2)
  - Preserved (NEVER stopped): sshd, adbd, eth0, lte_rst

Planned actions:
  1. Bring down Wi-Fi interface (without unloading USB host controller or killing eth0/SSH/ADB):
       if [ -x "$WIFI_INIT" ]; then "$WIFI_INIT" stop; elif [ -d /sys/class/net/wlan0 ]; then ip link set wlan0 down || ifconfig wlan0 down; fi
  2. Disable non-essential status LEDs (saving current state to $STATE_FILE):
       echo none > /sys/class/leds/work-sys/trigger
       echo 0 > /sys/class/leds/work-sys/brightness
       echo 0 > /sys/class/leds/led_spd/brightness
       echo 0 > /sys/class/leds/led_link/brightness
EOF
	if [ "$INCLUDE_LTE_WIFI_PWR" -eq 1 ]; then
		cat <<EOF
  3. Power-gate wireless/LTE rail (requested via --include-lte-wifi-pwr):
       echo 0 > /sys/class/leds/lte_wifi_pwr/brightness   # GPIO4_C1 (disables WS73V100/LTE rail on EVB)
EOF
	else
		cat <<EOF
  3. [SKIPPED] lte_wifi_pwr (GPIO4_C1) left untouched (pass --include-lte-wifi-pwr --apply to gate it)
EOF
	fi

	cat <<EOF

Exact restore commands (or run: $0 --mode restore --apply):
  echo heartbeat > /sys/class/leds/work-sys/trigger
  echo 1 > /sys/class/leds/work-sys/brightness
  echo 0 > /sys/class/leds/led_spd/brightness
  echo 0 > /sys/class/leds/led_link/brightness
  echo 1 > /sys/class/leds/lte_wifi_pwr/brightness   # only if gated
  "$WIFI_INIT" start                                  # on 6.1 only loads WS73V100 when usb_mode=host
EOF
}

cmd_quiet_wifi_off()
{
	print_quiet_plan
	if [ "$APPLY" -ne 1 ]; then
		printf '\n[DRY-RUN] No changes applied. Re-run with --apply on target RV1106 to execute.\n'
		return 0
	fi

	if [ "$FORCE_IFACE" -ne 1 ] && is_ssh_over_wlan0; then
		die "Current SSH_CONNECTION appears routed over wlan0; refusing to disable wlan0 (use wired eth0 or pass --force-iface)."
	fi

	printf '\n[APPLY] Executing reversible quiet-wifi-off actions...\n'
	: > "$STATE_FILE" || die "Cannot write state file: $STATE_FILE"

	if [ -d /sys/class/net/wlan0 ]; then
		if [ -x "$WIFI_INIT" ]; then
			"$WIFI_INIT" stop || printf 'WARN: %s stop returned non-zero\n' "$WIFI_INIT" >&2
		elif command -v ip >/dev/null 2>&1; then
			ip link set wlan0 down || printf 'WARN: ip link set wlan0 down failed\n' >&2
		elif command -v ifconfig >/dev/null 2>&1; then
			ifconfig wlan0 down || printf 'WARN: ifconfig wlan0 down failed\n' >&2
		fi
		printf 'wifi_stopped=1\n' >> "$STATE_FILE"
		printf '  wlan0: stop requested\n'
	else
		printf '  wlan0: absent (skipped)\n'
	fi

	for led in work-sys led_spd led_link; do
		ldir="/sys/class/leds/$led"
		if [ -d "$ldir" ]; then
			prev_trig=$(read_trigger_active "$ldir/trigger")
			prev_bri=$(read_first_line "$ldir/brightness")
			printf 'led:%s:%s:%s\n' "$led" "$prev_trig" "$prev_bri" >> "$STATE_FILE"
			if [ -w "$ldir/trigger" ] && [ "$led" = "work-sys" ]; then
				echo none > "$ldir/trigger"
			fi
			if [ -w "$ldir/brightness" ]; then
				echo 0 > "$ldir/brightness"
			fi
			printf '  led %s: set off (saved trigger=%s brightness=%s)\n' "$led" "$prev_trig" "$prev_bri"
		else
			printf '  led %s: absent (skipped)\n' "$led"
		fi
	done

	if [ "$INCLUDE_LTE_WIFI_PWR" -eq 1 ]; then
		ldir="/sys/class/leds/lte_wifi_pwr"
		if [ -d "$ldir" ]; then
			prev_bri=$(read_first_line "$ldir/brightness")
			printf 'led:lte_wifi_pwr:none:%s\n' "$prev_bri" >> "$STATE_FILE"
			if [ -w "$ldir/brightness" ]; then
				echo 0 > "$ldir/brightness"
				printf '  led lte_wifi_pwr: set 0 (saved brightness=%s)\n' "$prev_bri"
			else
				printf '  led lte_wifi_pwr: not writable (skipped)\n'
			fi
		else
			printf '  led lte_wifi_pwr: absent (skipped)\n'
		fi
	fi

	printf '[APPLY] Done. Restore state file saved at %s\n' "$STATE_FILE"
}

cmd_restore()
{
	printf '=== restore plan ===\n'
	if [ -r "$STATE_FILE" ]; then
		printf 'Using state file: %s\n' "$STATE_FILE"
		cat "$STATE_FILE"
	else
		printf 'State file %s not found; would apply RV1106 DTS defaults:\n' "$STATE_FILE"
		printf '  work-sys trigger=heartbeat, brightness=1\n'
		if [ "$INCLUDE_LTE_WIFI_PWR" -eq 1 ]; then
			printf '  lte_wifi_pwr brightness=1\n'
		fi
		printf '  %s start\n' "$WIFI_INIT"
	fi

	if [ "$APPLY" -ne 1 ]; then
		printf '\n[DRY-RUN] No changes applied. Re-run with --apply on target RV1106 to restore.\n'
		return 0
	fi

	printf '\n[APPLY] Restoring state...\n'
	if [ -r "$STATE_FILE" ]; then
		while IFS=: read -r kind name trig bri; do
			if [ "$kind" = "led" ]; then
				ldir="/sys/class/leds/$name"
				[ -d "$ldir" ] || continue
				if [ "$trig" != "N/A" ] && [ -n "$trig" ] && [ -w "$ldir/trigger" ]; then
					echo "$trig" > "$ldir/trigger" 2>/dev/null || true
				fi
				if [ "$bri" != "N/A" ] && [ -n "$bri" ] && [ -w "$ldir/brightness" ]; then
					echo "$bri" > "$ldir/brightness" 2>/dev/null || true
				fi
				printf '  led %s: restored trigger=%s brightness=%s\n' "$name" "$trig" "$bri"
			fi
		done < "$STATE_FILE"
		if grep -q '^wifi_stopped=1$' "$STATE_FILE" 2>/dev/null && [ -x "$WIFI_INIT" ]; then
			"$WIFI_INIT" start || printf 'WARN: %s start returned non-zero\n' "$WIFI_INIT" >&2
		fi
	else
		if [ -w /sys/class/leds/work-sys/trigger ]; then
			echo heartbeat > /sys/class/leds/work-sys/trigger
		fi
		if [ -w /sys/class/leds/work-sys/brightness ]; then
			echo 1 > /sys/class/leds/work-sys/brightness
		fi
		if [ "$INCLUDE_LTE_WIFI_PWR" -eq 1 ] && [ -w /sys/class/leds/lte_wifi_pwr/brightness ]; then
			echo 1 > /sys/class/leds/lte_wifi_pwr/brightness
		fi
		if [ -x "$WIFI_INIT" ]; then
			"$WIFI_INIT" start || printf 'WARN: %s start returned non-zero\n' "$WIFI_INIT" >&2
		fi
	fi
	printf '[APPLY] Restore complete.\n'
}

while [ "$#" -gt 0 ]; do
	case "$1" in
		--mode)
			[ "$#" -ge 2 ] || die "--mode requires a value"
			MODE="$2"
			shift 2
			;;
		--interval)
			[ "$#" -ge 2 ] || die "--interval requires a value"
			INTERVAL="$2"
			shift 2
			;;
		--count)
			[ "$#" -ge 2 ] || die "--count requires a value"
			COUNT="$2"
			shift 2
			;;
		--out)
			[ "$#" -ge 2 ] || die "--out requires a path"
			OUT_FILE="$2"
			shift 2
			;;
		--state-file)
			[ "$#" -ge 2 ] || die "--state-file requires a path"
			STATE_FILE="$2"
			shift 2
			;;
		--apply)
			APPLY=1
			shift
			;;
		--include-lte-wifi-pwr)
			INCLUDE_LTE_WIFI_PWR=1
			shift
			;;
		--force-iface)
			FORCE_IFACE=1
			shift
			;;
		-h|--help)
			usage
			exit 0
			;;
		*)
			usage >&2
			die "Unknown option: $1"
			;;
	esac
done

case "$MODE" in
	status)
		cmd_status
		;;
	sample)
		cmd_sample
		;;
	dry-run)
		print_quiet_plan
		printf '\n[DRY-RUN] No changes applied.\n'
		;;
	quiet-wifi-off)
		cmd_quiet_wifi_off
		;;
	restore)
		cmd_restore
		;;
	*)
		usage >&2
		die "Unsupported --mode: $MODE"
		;;
esac
