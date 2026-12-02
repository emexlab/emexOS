if [ "${TERM:-}" = linux ] && [ -z "${FBTERM:-}" ] && [ ! -e "$HOME/.nofbterm" ] &&
   [ -x /usr/bin/fbterm ] && [ -w /dev/fb0 ]; then
    case $(tty 2>/dev/null) in
    /dev/tty[0-9]*)
        FBTERM=1
        export FBTERM
        if fbterm; then
            exit
        fi
        unset FBTERM
        ;;
    esac
fi
