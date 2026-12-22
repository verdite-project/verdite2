#ifndef KF_PLATFORM_GOLD_PICKUP_H
#define KF_PLATFORM_GOLD_PICKUP_H

// Gold in the player's reach goes into the purse without a press, whichever
// way they face (gameplay.gold_pickup, off). A chest is still opened by hand;
// its gold is then taken as the lid comes up. main's GoldLoot. GAME does it, at
// the end of the player's update (port/game/gold_pickup.cpp).

namespace kf {
struct GoldPickupOptions {
    bool enabled = false; // gameplay.gold_pickup
};
void gold_pickup_set_options(const GoldPickupOptions &options);
}

#endif // KF_PLATFORM_GOLD_PICKUP_H
