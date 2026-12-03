/* A C target of the plugin's own, built from the engine's project as well: it reaches tiny's header through the
   package's target it links. */
#include <tiny.h>
int beta_glue_value(void) { return tiny_value() * 6; }
