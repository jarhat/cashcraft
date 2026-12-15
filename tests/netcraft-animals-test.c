#include <assert.h>
#include <math.h>
#include <string.h>
#include <GL/glew.h>
#include "../NetCraft/src/animals.h"

static double now;
double glfwGetTime(void) { return now; }

#define TXID "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define CATEGORY "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"

int main(void) {
    assert(transaction_monster(499, "bch") == ZOMBIE);
    assert(transaction_monster(500, "bch") == BRUTE);
    assert(transaction_monster(3999, "unknown") == BRUTE);
    assert(transaction_monster(4000, "bch") == GOLEM);
    assert(transaction_monster(5000, "token") == WRAITH);
    assert(transaction_monster(300, "nft") == REGENT);
    float distance;
    animals_update(1, 0, 0, -3, 0, "aaaaaa...aaaaaa", false, 0, 3);
    animals_transaction("MT,1,1000,unknown," TXID);
    const MobTransaction *tx = animals_inspect(0, 1, 0, 0, 0, -1, 12);
    assert(tx && !strcmp(tx->txid, TXID) && !strcmp(tx->details, "Brute | 1000 B | Unknown"));
    animals_transaction("MT,1,1000,bch," TXID ",999999,-");
    assert(!strcmp(tx->details, "Skitter | 1000 B | 0.00999999 BCH"));
    animals_transaction("MT,1,1000,bch," TXID ",1000000,-");
    assert(!strcmp(tx->details, "Brute | 1000 B | 0.01000000 BCH"));
    animals_transaction("MT,1,100,bch," TXID ",100000000,-");
    assert(!strcmp(tx->details, "Golem | 100 B | 1.00000000 BCH"));
    animals_transaction("MT,1,100,token," TXID ",1," CATEGORY);
    assert(!strcmp(tx->details, "Bat | 100 B | CashToken | 0.00000001 BCH"));
    animals_transaction("MT,1,100,nft," TXID ",10000000000," CATEGORY);
    assert(!strcmp(tx->details, "Bat | 100 B | CashToken NFT | 100.00000000 BCH"));
    animals_transaction("MT,1,100,nft," TXID ",1," TXID);
    assert(!strcmp(tx->details, "Regent | 100 B | CashToken NFT | 0.00000001 BCH"));
    assert(!animals_inspect(0, 1, 0, 0, 0, 1, 12));
    assert(!animals_inspect(0, 1, 0, 0, 0, -1, 2));
    animals_update(2, 0, 0, -2, 0, "bbbbbb...bbbbbb", true, 0, 0);
    assert(animals_target(0, 1.7f, 0, 0, 0, -1, &distance) == 1);
    assert(fabsf(distance - 2.5f) < .04f);
    assert(!animals_target(0, 3, 0, 0, 0, -1, &distance));
    assert(!animals_target(1, 1.7f, 0, 0, 0, -1, &distance));
    animals_update(1, 0, 0, -3, 0, "aaaaaa...aaaaaa", true, 0, 0);
    assert(!animals_target(0, 1.7f, 0, 0, 0, -1, &distance));
    animals_update(1, 0, 0, -6, 0, "aaaaaa...aaaaaa", false, 0, 2);
    now = 1;
    assert(!animals_target(0, 1.7f, 0, 0, 0, -1, &distance));
    animals_clear();
    return 0;
}
