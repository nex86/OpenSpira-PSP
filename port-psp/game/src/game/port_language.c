/* The International disc has all its texts twice, in Japanese and in English. On the PS2 a new game asks for one of them, and the game keeps the answer in the
 * save. Here the option "Language" (port_english) decides, which the launcher has, too: the environment of the texts is loaded in that language at the start, the saves get
 * it when they are loaded, and the question does not come (port). The game's own row "Language" of the page "Config" changes the option (config_language), and the game
 * reads the texts anew when the page closes, as on the PS2. The other discs have one language each. */
#include "common.h"
#include "ffx/atel_expansion.h"
#include "ffx/funcs_atel.h"
#include "ffx/port_keys.h"

/* The question stands in the script that begins a new game: message 8 is its title, 9 the question with its two answers. The new save is in no room yet. */
int port_asks_language(const char *text)
{
#ifdef FFX_TARGET_JP_INTL
    return (TkGetNowEventJumpMapNo() & 0xFFFF) == 0xFFFF && (text == Msg_Text(8) || text == Msg_Text(9));
#else
    return 0;
#endif
}
