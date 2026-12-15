import { test } from 'node:test';
import assert from 'node:assert/strict';
import { cosmeticRecipes, setupGameCosmetics } from '../src/game-cosmetics.js';

const category = 'ae'.repeat(32);
const token = (amount, nft, id = category) => ({ token: { amount, category: id, nft } });
const nft = { capability: 'none', commitment: 'fe12' };

test('only owned categories and valid NFTs unlock cosmetic recipes, independent of quantities', () => {
  const empty = cosmeticRecipes([{}, token(0n), token(-1), token(2, null, 'bad'), token(0, { ...nft, commitment: 'x' })]);
  assert.equal(empty.outfits.size + empty.crowns.size, 0);
  const owned = cosmeticRecipes([
    token(1n), token('20', null, category.toUpperCase()), token(0, nft), token(0, nft),
    token(undefined, { capability: 'mutable', commitment: '' }, 'b'.repeat(64)),
  ]);
  assert.equal(owned.outfits.size, 4);
  assert.equal(owned.crowns.size, 2);
  assert.deepEqual(cosmeticRecipes([token(1)]).outfits, cosmeticRecipes([token(0, nft)]).outfits);
});

test('only drawn styles reach NetCraft; a lost NFT, wallet switch or disconnect removes equipment', t => {
  const originalOption = globalThis.Option;
  t.after(() => { globalThis.Option = originalOption; });
  globalThis.Option = class { constructor(label, value) { Object.assign(this, { label, value }); } };
  const elements = {};
  const $ = id => elements[id] ??= {
    replaceChildren(option) { this.options = [option]; },
    add(option) { this.options.push(option); },
    addEventListener(type, handler) { this[type] = handler; },
  };
  const messages = [];
  $('game-frame').contentWindow = { postMessage: message => messages.push(message) };
  const current = () => messages.at(-1);
  let wallet = null;
  const update = setupGameCosmetics($, () => wallet);
  const outfit = $('cosmetic-outfit');
  const crown = $('cosmetic-crown');
  const craft = $('cosmetic-craft');
  update(true);
  assert.ok(craft.disabled);
  const plain = current();
  wallet = { owner: 'wallet-one', utxos: [token(0n, nft)] };
  update(true);
  assert.deepEqual(current(), plain);
  outfit.value = outfit.options[2].value;
  crown.value = crown.options[1].value;
  craft.click();
  const styled = current();
  assert.deepEqual(Object.keys(styled).sort(), ['chevron', 'crown', 'outfit', 'type']);
  assert.equal(styled.type, 'netcraft-appearance');
  assert.equal(styled.chevron, true);
  assert.ok(Number.isInteger(styled.crown) && Number.isInteger(styled.outfit));
  wallet.utxos = [token(1n)];
  update(true);
  assert.deepEqual(current(), { ...styled, crown: null });
  wallet.owner = 'wallet-two';
  update(true);
  assert.deepEqual(current(), plain);
  outfit.value = outfit.options[1].value;
  craft.click();
  assert.notDeepEqual(current(), plain);
  wallet = null;
  update(true);
  assert.deepEqual(current(), plain);
  assert.equal(outfit.options.length, 1);
  const count = messages.length;
  update(false);
  assert.equal(messages.length, count);
});
