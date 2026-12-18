# TermChat : fonction "mj" pour bash et zsh (chargée depuis /etc/profile.d).
# Le programme mj ne peut pas changer le dossier de ce terminal : il écrit le dossier voulu dans
# /run/termchat-cd.<pid du shell> et cette fonction s'y déplace après l'appel.
mj() {
    TERMCHAT_SHELL_PID=$$ command mj "$@"
    local rc=$?
    local f="/run/termchat-cd.$$"
    if [ -f "$f" ]; then
        local d
        d="$(cat "$f")"
        rm -f "$f"
        [ -d "$d" ] && cd "$d"
    fi
    return $rc
}
