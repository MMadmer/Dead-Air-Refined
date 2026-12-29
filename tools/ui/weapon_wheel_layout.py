# The wheel of weapons (CUIWeaponWheel): ui_weapon_wheel.xml for 4:3 and _16 for 16:9.
#
#   python tools\ui\weapon_wheel_layout.py
import layout

U = layout.U
OUTER, INNER = 408, 214


def wheel(p):
    p.comment('Eleven fixed places round the middle of the screen, held open with one button. The view draws them: outer and inner '
              'are the radii of the ring, cell the side of a cell of the bag past which no picture is enlarged (units of 768 '
              'lines). dead: how far the stick is pushed before it points. hold: how long the button is held before the wheel '
              'opens (seconds); let go earlier, it takes the previous weapon. slowest: the pace the game '
              'keeps meanwhile, a share of its own. The looks are the wheel_* of ui_theme.xml.')
    cx, cy = p.W / 2, p.H / 2
    num = layout.num
    with p.node('weapon_wheel', outer=num(OUTER * U), inner=num(INNER * U), cell=num(layout.CELL * U), dead='0.45', hold='0.18', slowest='0.25'):
        p.comment('the name of what is pointed at; one too long for the line is set smaller, in two')
        p.head('title', cx - 170, cy - 46, 340, 56, size=40, align='c')
        p.text('title_long', cx - 170, cy - 74, 340, 80, size=26, align='c', valign='b', stencil=True, wrap=True)
        p.comment('what is loaded or how many are left; the rounds beside those in the weapon; the word of an empty place')
        p.leaf('rounds', cx - 145, cy + 24, 290, 26)
        p.text('detail', cx - 170, cy + 20, 340, 32, size=22, color='text_dim', align='c')


if __name__ == '__main__':
    layout.write('ui_weapon_wheel.xml', wheel, keeps=['weapon_wheel', 'weapon_wheel:title', 'weapon_wheel:detail'])
