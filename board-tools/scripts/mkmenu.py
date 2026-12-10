"""Build menu.sh from menu.in.sh: the ORPHAN/L3+ block-letter banner (yellow to red) and the version."""
import os
HERE = os.path.dirname(os.path.abspath(__file__))
VERSION = '1.1'
F = {
    'O': [" ### ", "#   #", "#   #", "#   #", " ### "],
    'R': ["#### ", "#   #", "#### ", "#  # ", "#   #"],
    'P': ["#### ", "#   #", "#### ", "#    ", "#    "],
    'H': ["#   #", "#   #", "#####", "#   #", "#   #"],
    'A': [" ### ", "#   #", "#####", "#   #", "#   #"],
    'N': ["#   #", "##  #", "# # #", "#  ##", "#   #"],
    '/': ["    #", "   # ", "  #  ", " #   ", "#    "],
    'L': ["#    ", "#    ", "#    ", "#    ", "#####"],
    '3': ["#### ", "    #", " ### ", "    #", "#### "],
    '+': ["     ", "  #  ", "#####", "  #  ", "     "],
}
COLS = ['Y1', 'O1', 'O2', 'R1', 'R2']
BS = chr(92)
lines = []
for r in range(5):
    row = "  ".join(F[c][r] for c in "ORPHAN/L3+").replace('#', '█')
    lines.append("    printf '  %s%s%s" + BS + "n' \"$B$" + COLS[r] + "\" '" + row + "' \"$R\"")
s = open(os.path.join(HERE, 'menu.in.sh'), encoding='utf-8').read()
s = s.replace('@BANNER@', '\n'.join(lines)).replace('@VERSION@', VERSION)
open(os.path.join(HERE, 'menu.sh'), 'w', encoding='utf-8', newline='\n').write(s)
print('menu.sh', VERSION)
