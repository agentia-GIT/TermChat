#!/bin/sh
# Installe TermChat (mj) pour Kali Linux en mode root : /opt/termchat + commande "mj" + fonction shell.
# Peut être relancé à tout moment (mise à jour) : les réglages dans /root/.config/termchat sont conservés.
set -e
if [ "$(id -u)" -ne 0 ]; then
  if command -v sudo >/dev/null 2>&1; then exec sudo sh "$0" "$@"; fi
  echo "Lancez ce script en root (sudo ./install.sh)." >&2; exit 1
fi
SRC="$(cd "$(dirname "$0")" && pwd)"
DEST=/opt/termchat
[ -f "$SRC/mj" ] || { echo "Fichier mj introuvable à côté de install.sh." >&2; exit 1; }
mkdir -p "$DEST"
# arrête l'ancien service pour libérer le modèle
[ -x "$DEST/mj" ] && "$DEST/mj" --stop >/dev/null 2>&1 || true
cp "$SRC/mj" "$DEST/mj.new" && chmod 755 "$DEST/mj.new" && mv -f "$DEST/mj.new" "$DEST/mj"
for f in termchat.sh termchat-gui LISEZMOI.txt install.sh LICENSE-llama.cpp.txt composants.json; do [ -f "$SRC/$f" ] && cp -f "$SRC/$f" "$DEST/$f"; done
chmod 755 "$DEST/termchat-gui" 2>/dev/null || true
ln -sf "$DEST/mj" /usr/local/bin/mj
# interface graphique : commande "mj-gui" et entrée dans le menu des applications
if [ -f "$DEST/termchat-gui" ]; then
  ln -sf "$DEST/termchat-gui" /usr/local/bin/mj-gui
  mkdir -p /usr/share/applications
  cat > /usr/share/applications/termchat.desktop <<EOF
[Desktop Entry]
Type=Application
Name=TermChat
Comment=Assistant en console : mj + une phrase
Exec=/opt/termchat/termchat-gui
Icon=utilities-terminal
Terminal=false
Categories=System;Utility;
EOF
fi
# fonction shell "mj" : permet à "mj va dans documents" de changer le dossier du terminal (bash et zsh)
cp -f "$SRC/termchat.sh" /etc/profile.d/termchat.sh
add_hook() {
  f="$1"; [ -f "$f" ] || return 0
  grep -q 'profile.d/termchat.sh' "$f" 2>/dev/null || printf '\n# TermChat\n[ -f /etc/profile.d/termchat.sh ] && . /etc/profile.d/termchat.sh\n' >> "$f"
}
add_hook /etc/bash.bashrc
add_hook /etc/zsh/zshrc
add_hook /root/.bashrc
add_hook /root/.zshrc
echo "TermChat installé dans $DEST (commande : mj)."
echo "Interface graphique : mj --gui   (ou menu des applications, ou commande mj-gui)"
echo "Ouvrez un NOUVEAU terminal, puis : mj --config   (choisir le modèle .gguf)   puis : mj ouvre firefox"
