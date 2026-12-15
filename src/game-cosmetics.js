import { inspectNft } from './nft-inspection.js';

const dyes = ['Jade', 'Coral', 'Amber', 'Azure', 'Violet', 'Rose'];

function dye(seed) {
  let hash = 0;
  for (const char of seed) hash = (Math.imul(hash, 31) + char.charCodeAt(0)) >>> 0;
  return hash % dyes.length;
}

export function cosmeticRecipes(utxos) {
  const outfits = new Map();
  const crowns = new Map();
  for (const { token } of utxos) {
    if (typeof token?.category !== 'string' || !/^[a-f0-9]{64}$/i.test(token.category)) continue;
    const category = token.category.toLowerCase();
    const { capability, commitment } = inspectNft(token.nft);
    const nft = capability && commitment !== null;
    if (!nft && !/^0*[1-9]\d*$/.test(String(token.amount))) continue;
    const color = dye(category);
    const label = `${category.slice(0, 6)}…${category.slice(-4)}`;
    for (const pattern of ['Sash', 'Chevron']) {
      outfits.set(`${category}:${pattern}`, { label: `${dyes[color]} ${pattern} · ${label}`, color, pattern });
    }
    if (nft) {
      const key = `${category}:${commitment}`;
      const gem = dye(key);
      crowns.set(key, { label: `${dyes[gem]} crown · ${label} · ${commitment.slice(0, 8) || 'empty'}`, color: gem });
    }
  }
  return { outfits, crowns };
}

export function setupGameCosmetics($, getWallet) {
  const panel = $('game-cosmetics');
  const outfit = $('cosmetic-outfit');
  const crown = $('cosmetic-crown');
  const craft = $('cosmetic-craft');
  const status = $('cosmetic-status');
  let owner;
  let wornOutfit = '';
  let wornCrown = '';
  let scan = null;
  let recipes = cosmeticRecipes([]);

  function render() {
    const tunic = recipes.outfits.get(wornOutfit);
    const head = recipes.crowns.get(wornCrown);
    const equipped = [tunic, head].filter(Boolean).map(item => item.label);
    status.textContent = !owner ? 'Connect a wallet to unlock styles.' :
      !recipes.outfits.size ? 'No CashTokens found. Refresh wallet balances to check again.' :
      equipped.length ? `Wearing: ${equipped.join(' + ')}` : 'Default appearance';
    if (panel.hidden) return;
    // The sandboxed game has an opaque origin. Only send the drawn design, never recipe keys.
    $('game-frame').contentWindow?.postMessage({
      type: 'netcraft-appearance',
      outfit: tunic?.color ?? null,
      chevron: tunic?.pattern === 'Chevron',
      crown: head?.color ?? null,
    }, '*');
  }

  function populate(select, choices, placeholder) {
    const pending = select.value;
    select.replaceChildren(new Option(placeholder, ''));
    for (const [key, choice] of choices) select.add(new Option(choice.label, key));
    select.disabled = !choices.size;
    select.value = choices.has(pending) ? pending : '';
  }

  function update(active = !panel.hidden, equip = false) {
    panel.hidden = !active;
    const wallet = getWallet();
    const changed = wallet?.owner !== owner;
    if (changed) {
      owner = wallet?.owner;
      wornOutfit = wornCrown = outfit.value = crown.value = '';
    }
    if (changed || wallet?.utxos !== scan) {
      scan = wallet?.utxos;
      recipes = cosmeticRecipes(scan ?? []);
      populate(outfit, recipes.outfits, 'Plain tunic');
      populate(crown, recipes.crowns, recipes.crowns.size ? 'No crown' : 'Requires a CashToken NFT');
    }
    if (equip && !changed) {
      wornOutfit = outfit.value;
      wornCrown = crown.value;
    }
    if (!recipes.outfits.has(wornOutfit)) wornOutfit = '';
    if (!recipes.crowns.has(wornCrown)) wornCrown = '';
    craft.disabled = !recipes.outfits.size;
    render();
  }

  craft.addEventListener('click', () => {
    if (!panel.hidden) update(true, true);
  });
  return update;
}
