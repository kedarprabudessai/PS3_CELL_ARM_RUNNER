set -e
sh guest.sh
python3 world.py
powerpc64-linux-gnu-as -mbig -mppc64 -o scene.o scene.s
powerpc64-linux-gnu-ld -m elf64ppc -T ppe.ld -o scene.elf scene.o
powerpc64-linux-gnu-objdump -d scene.elf > scene.dis
