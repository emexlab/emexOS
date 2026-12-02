alias ls='ls --color=auto'
alias grep='grep --color=auto'

if [ "${TERM:-}" = fbterm ]; then
    export COLORTERM=fbterm
fi

if [ "${TERM:-}" = linux ] && [ ! -e "${XDG_CONFIG_HOME:-$HOME/.config}/fastfetch/config.jsonc" ]; then
    alias fastfetch='fastfetch -c /etc/xdg/fastfetch/console.jsonc'
fi
