// Octane - Cash: fills the wallet with the game's own cash cheat, which ViceHook runs (the game lets a wallet hold $20,000), and pays
// into the BuckMe account the way the game itself does, so its limit is the game's as well.
#include "features.h"

#include <cstddef>
#include <cstring>

#ifdef OCTANE_TEST
int64_t testBank(int64_t amount);  // the tests' own account: takes what fits, and says how much it holds
#endif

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

std::string dollars(int64_t amount) {
    std::string out = format("%lld", static_cast<long long>(amount));
    for (int i = int(out.size()) - 3; i > (amount < 0 ? 1 : 0); i -= 3) out.insert(size_t(i), ",");
    return "$" + out;
}

// ---- BuckMe ---------------------------------------------------------------------------------------------------------------------
// Build 1.0.2.1. The places are from Kerosene's published notes; how they are used was read in the game's own payment routine
// (0x2EC47E0), which does the same for the wallet: look for slots with room, open a transaction, add an entry per slot, commit it.
enum class Paid { Yes, Full, Failed };

#ifdef OCTANE_TEST
bool bankKnown() { return true; }
int64_t bankBalance() { return testBank(0); }
Paid payBank(int64_t amount) {
    const int64_t before = testBank(0);
    return testBank(amount) > before ? Paid::Yes : Paid::Full;
}
#else
constexpr uint32_t kMoney = 0x7C407083, kBank = 0x545AA73A, kReason = 0xBC9403C8;  // the item, the account, "you were paid"
enum Place { kInventory, kHolds, kAccount, kRoom, kBegin, kEntry, kAdd, kDrop, kCommit, kFree, kPlaces };
constexpr struct { uint32_t at; uint64_t starts; } kGame[kPlaces] = {
    {0x50AB0D0, 0x000017E828EC8348ull},
    {0x0B1EF00, 0x00A0EC8148535756ull},
    {0x3338D40, 0x0787E858058B4856ull},
    {0x08F8C70, 0x5756544156415741ull},
    {0x2EC2410, 0x8D48D08928EC8348ull},
    {0x2EBA520, 0x5355575656415741ull},
    {0x15A4F20, 0xEC81485357565641ull},
    {0x0BFE920, 0x4853575656415741ull},
    {0x0DAABA0, 0x4820EC8348535756ull},
    {0x4D9C130, 0xCCCCCC0000001BE9ull},
};
constexpr uint32_t kPlayer = 0xAB56E38, kNoTransaction = 0xAB3CD80, kNewItem = 0xABB6900;

uint8_t* base() { return static_cast<uint8_t*>(getGameBase()); }
template <class F> F* call(Place p) { return reinterpret_cast<F*>(base() + kGame[p].at); }
template <class T> T at(const void* p, size_t offset) {
    T out;
    std::memcpy(&out, static_cast<const uint8_t*>(p) + offset, sizeof out);
    return out;
}

bool bankKnown() {
    static const bool s_known = [] {
        bool ok = base() && getGameVersion() == 1794606036;
        for (const auto& g : kGame) ok = ok && at<uint64_t>(base(), g.at) == g.starts;
        note(ok ? "cash: the game's bank is known" : "cash: this game build's bank is unknown, so BuckMe is off");
        return ok;
    }();
    return s_known;
}

void* inventory() {
    const void* player = at<void*>(base(), kPlayer);
    return player ? call<void*(uint32_t)>(kInventory)(at<uint32_t>(player, 0x9C)) : nullptr;
}

int64_t bankBalance() {
    void* mine = inventory();
    return mine ? call<int64_t(void*, uint32_t, uint32_t)>(kHolds)(mine, kMoney, kBank) : 0;
}

struct Slot {                   // a place money can go, and how much of the amount it takes
    uint64_t owner, item, more[2];
    int64_t takes;
    uint64_t spare;
    uint32_t id, end;
};
struct Slots {                  // four of its own; with more, the game takes memory for them
    uint32_t room = 4, count = 0;
    Slot* first = own;
    Slot own[4] = {};
};
static_assert(sizeof(Slot) == 0x38 && offsetof(Slot, takes) == 0x20 && offsetof(Slot, id) == 0x30 && offsetof(Slots, own) == 0x10, "the game's layout");

Paid payBank(int64_t amount) {
    void* mine = inventory();
    void* account = call<void*(uint32_t)>(kAccount)(kBank);
    void* ledger = mine ? at<void*>(mine, 0x198) : nullptr;
    if (!ledger || !account) return Paid::Failed;

    Slots slots;
    const bool found = call<bool(void*, uint32_t, int64_t, Slots*, void*, void*)>(kRoom)(ledger, kMoney, amount, &slots, account, nullptr);
    Paid result = Paid::Full;
    void* deal = nullptr;
    const uint8_t flags = 0;
    int64_t left = amount;
    for (uint32_t i = 0; found && i < slots.count && left > 0; ++i) {
        const Slot& slot = slots.first[i];
        if (!slot.id || !slot.owner || !slot.item || slot.takes <= 0) continue;
        if (!deal) deal = call<void*(void*, uint32_t, uint8_t)>(kBegin)(ledger, kReason, flags);
        if (!deal) {
            result = Paid::Failed;
            break;
        }
        const int64_t part = slot.takes < left ? slot.takes : left;
        left -= part;
        alignas(16) uint8_t item[16], entry[0x240] = {};  // the game's own is 0x1E8 long
        std::memcpy(item, base() + kNewItem, sizeof item);
        call<void(void*, uint32_t, int64_t, const Slot*, uint32_t, uint8_t, uint32_t, const void*, uint64_t, uint8_t)>(kEntry)(
            entry, kMoney, part, &slot, slot.id, 0, kReason, item, 0, 1);
        call<void(void*, void*, uint8_t)>(kAdd)(deal, entry, flags);
        call<void(void*)>(kDrop)(entry);
    }
    if (deal) {
        uint32_t number = at<uint32_t>(base(), kNoTransaction);
        if (at<uint32_t>(deal, 0x16C)) call<void(void*, uint32_t*, void**)>(kCommit)(ledger, &number, &deal);
        else reinterpret_cast<void (*)(void*, int)>(at<void*>(at<void*>(deal, 0), 0x18))(deal, 1);  // nothing in it: thrown away
        result = number == at<uint32_t>(base(), kNoTransaction) ? Paid::Failed : Paid::Yes;
    }
    if (slots.first && slots.first != slots.own) call<void(void*)>(kFree)(slots.first);
    return result;
}
#endif

constexpr int kAmounts[] = {1000, 5000, 10000, 50000, 100000, 500000, 1000000, 10000000, 100000000};
constexpr int kAmountCount = int(sizeof kAmounts / sizeof *kAmounts);
int g_amount = 4;

// In a later:: job.
void addBank(int amount) {
    const int64_t before = bankBalance();
    const Paid paid = payBank(amount);
    for (const double until = seconds() + 3; paid == Paid::Yes && bankBalance() <= before && seconds() < until;) WAIT(0);
    const int64_t came = bankBalance() - before;
    note(format("cash: BuckMe %d asked, %s, $%lld -> $%lld", amount, paid == Paid::Yes ? "paid" : paid == Paid::Full ? "no room" : "failed",
                static_cast<long long>(before), static_cast<long long>(before + came)));
    if (paid == Paid::Full) return say("Your BuckMe account is at its limit");
    if (came <= 0) return say("The game didn't take the payment: try again outside a mission");
    say(came < amount ? dollars(came) + " added: your BuckMe account is at its limit now" : dollars(came) + " added to BuckMe");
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

void rows(menu::Page& page) {
    if (bankKnown()) {
        page.heading("BuckMe");
        menu::Row& row = page.button("Add to BuckMe", "Left and right choose how much, and picking it pays it into your account. What goes over the "
                                     "account's limit isn't added; the limit grows with the story.", [] {
            const int amount = kAmounts[g_amount];
            later::run([amount] { addBank(amount); });
        });
        row.turn = [](int by) { g_amount = (g_amount + by + kAmountCount) % kAmountCount; };
        row.value = [] { return dollars(kAmounts[g_amount]); };
        page.text("BuckMe now", [] { return dollars(bankBalance()); });
    }
    if (!hook::canAddCash()) return;
    page.heading("Wallet");
    page.button("Fill Wallet", "Fills your wallet to $20,000, the most the game lets you carry. It uses the game's own cash cheat.", [] {
        later::run([] { fill(true); });
    }).value = [] { return dollars(balance()); };
    page.toggle("Keep Wallet Full", &g_keep.on, "Fills it again whenever you have less than $5,000.");
}

}  // namespace

void start() {
    config::bind("player.keep_wallet_full", &g_keep.on);
    config::bind("player.buckme_amount", &g_amount, 0, kAmountCount - 1);
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Cash & Bank";
    s_page.active = [] { return g_keep.on; };
    s_page.fill = rows;
    return &s_page;
}

void tick(double now) {
    if (g_keep.step() == Change::On) g_next = 0;
    if (!g_keep.on || !hook::canAddCash() || now < g_next) return;
    g_next = now + 2;
    if (balance() < kLow && !later::busy()) later::run([] { fill(false); });
}

}  // namespace cash
