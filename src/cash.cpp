// Octane - Cash: fills the wallet with the game's own cash cheat, which ViceHook runs. The game lets a wallet hold $20,000.
#include "features.h"

namespace cash {
namespace {

constexpr int kFull = 20000, kLow = 5000;
Switch g_keep;
double g_next = 0;              // when the wallet is looked at again

// Story money is an item you carry.
int balance() {
    constexpr Hash kCash = 0x7C407083;
    return INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(game::me()), kCash, TRUE);
}

std::string dollars(int amount) {
    return amount < 1000 ? format("$%d", amount) : format("$%d,%03d", amount / 1000, amount % 1000);
}

// In a later:: job. The cheat can need a few tries, and the money comes some frames after it.
void fill(bool byHand) {
    const int before = balance();
    if (before >= kFull) {
        if (byHand) say("Your wallet is full: the game's limit is $20,000");
        return;
    }
    bool ran = false;
    for (int i = 0; i < 10 && !(ran = hook::addCash()); ++i) WAIT(0);
    for (const double until = seconds() + 3; ran && balance() <= before && seconds() < until;) WAIT(0);
    const int after = balance();
    note(format("cash: %s, $%d -> $%d", ran ? "the cheat ran" : "the cheat didn't run", before, after));
    if (after > before) return say("Your wallet has " + dollars(after) + " now");
    g_next = seconds() + 60;  // Keep Wallet Full doesn't nag
    if (byHand) say("The game added no cash: try again in a moment, outside a mission");
}

}  // namespace

void start() { config::bind("player.keep_wallet_full", &g_keep.on); }

void rows(menu::Page& page) {
    if (!hook::canAddCash()) return;
    page.button("Fill Wallet", "Fills your wallet to $20,000, the most the game lets you carry. It uses the game's own cash cheat.", [] {
        later::run([] { fill(true); });
    }).value = [] { return dollars(balance()); };
    page.toggle("Keep Wallet Full", &g_keep.on, "Fills it again whenever you have less than $5,000.");
}

void tick(double now) {
    if (g_keep.step() == Change::On) g_next = 0;
    if (!g_keep.on || !hook::canAddCash() || now < g_next) return;
    g_next = now + 2;
    if (balance() < kLow && !later::busy()) later::run([] { fill(false); });
}

}  // namespace cash
