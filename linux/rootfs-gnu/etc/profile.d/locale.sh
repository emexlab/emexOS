if [ -z "${LANG:-}" ] && [ -r /etc/locale.conf ]; then
	set -a
	. /etc/locale.conf
	set +a
fi
