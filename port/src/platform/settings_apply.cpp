#include <kf/platform/settings_apply.h>

#include <kf/audio/positional.h>
#include <kf/audio/sound.h>
#include <kf/platform/gold_pickup.h>
#include <kf/platform/hit_flash.h>
#include <kf/platform/host.h>

namespace kf {
void apply_settings(const Settings &settings) {
    analog_set_options(settings.analog);
    death_reload_set_options(settings.death_reload);
    enemy_turn_set_options(settings.enemy_turn);
    cursor_memory_set_options(settings.cursor_memory);
    conversation_set_options(settings.conversation);
    item_turn_set_options(settings.item_turn);
    bow_rumble_set_options(settings.bow_rumble);
    gear_compare_set_options(settings.gear_compare);
    hit_flash_set_options(settings.hit_flash);
    gold_pickup_set_options(settings.gold_pickup);
    sound_set_options(settings.sound);
    positional_set_mode(settings.sound.positional);
    save_states_set_options(settings.save_states);
    host_apply_settings(settings);
}
} // namespace kf
