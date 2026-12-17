// Wraps gba-ds/src/libretro.c with prefixed symbols for static fusion into DenPocket.
#include "gbads_embedded.h"

#ifdef RETRO_API
#undef RETRO_API
#endif
#define RETRO_API

#define retro_set_environment gbads_retro_set_environment
#define retro_set_video_refresh gbads_retro_set_video_refresh
#define retro_set_audio_sample gbads_retro_set_audio_sample
#define retro_set_audio_sample_batch gbads_retro_set_audio_sample_batch
#define retro_set_input_poll gbads_retro_set_input_poll
#define retro_set_input_state gbads_retro_set_input_state
#define retro_init gbads_retro_init
#define retro_deinit gbads_retro_deinit
#define retro_api_version gbads_retro_api_version
#define retro_get_system_info gbads_retro_get_system_info
#define retro_get_system_av_info gbads_retro_get_system_av_info
#define retro_set_controller_port_device gbads_retro_set_controller_port_device
#define retro_reset gbads_retro_reset
#define retro_run gbads_retro_run
#define retro_serialize_size gbads_retro_serialize_size
#define retro_serialize gbads_retro_serialize
#define retro_unserialize gbads_retro_unserialize
#define retro_cheat_reset gbads_retro_cheat_reset
#define retro_cheat_set gbads_retro_cheat_set
#define retro_load_game gbads_retro_load_game
#define retro_load_game_special gbads_retro_load_game_special
#define retro_unload_game gbads_retro_unload_game
#define retro_get_region gbads_retro_get_region
#define retro_get_memory_data gbads_retro_get_memory_data
#define retro_get_memory_size gbads_retro_get_memory_size

#include "../../gba-ds/src/libretro.c"

bool gbads_has_game_profile(void) {
    if (!loaded) {
        return false;
    }
    return profile_find(emu.gameCode) != NULL ||
           hud.hudProf != NULL ||
           hud.combatProf != NULL ||
           pickProf != NULL;
}
