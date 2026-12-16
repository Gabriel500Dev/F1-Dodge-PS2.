#!/usr/bin/env bash
# Compila o ELF (Docker ps2dev) e monta a ISO para OPL/PCSX2.
# Requisitos no PC: docker e mkisofs (ou genisoimage).
#   Ubuntu/Debian: sudo apt install docker.io genisoimage
set -euo pipefail
cd "$(dirname "$0")"

ID="SLUS_999.99"          # ID ficticio, so um nome de arquivo para o OPL
TITLE="F1 Dodge"

echo "==> Compilando o ELF..."
docker run --rm -v "$PWD":/src -w /src ps2dev/ps2dev:latest make clean all

echo "==> Montando a ISO..."
rm -rf iso_root
mkdir iso_root
cp f1dodge.elf "iso_root/$ID"
printf 'BOOT2 = cdrom0:\\%s;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n' "$ID" > iso_root/SYSTEM.CNF

MK="$(command -v mkisofs || command -v genisoimage || true)"
if [ -z "$MK" ]; then
    echo "Instale mkisofs ou genisoimage." >&2
    exit 1
fi

"$MK" -iso-level 1 -sysid PLAYSTATION -V F1DODGE -o "$ID.$TITLE.iso" iso_root

echo
echo "Pronto:"
echo "  ELF (PCSX2):  f1dodge.elf"
echo "  ISO (OPL):    $ID.$TITLE.iso  -> copie para a pasta CD do pen-drive"
