use super::{chunked, params, send, Connection, OptionalExtension, Player, State};
use rusqlite::Result;

type Stacks = [u32; 256];
const CHEST: i32 = 14;
const BENCH: i32 = 53;
const PICK: u8 = 240;
const AXE: u8 = 241;
const USES: i32 = 64;
const HAND_USES: i32 = 8;
pub const DEFAULT_RECIPES: &str = include_str!("recipes.txt");

#[derive(Clone)]
pub struct Gear {
    pack: Stacks,
    // -1 = not crafted, 0 = broken but repairable.
    tools: [i32; 2],
    equipped: u8,
}

impl Default for Gear {
    fn default() -> Self {
        Self {
            pack: [0; 256],
            tools: [-1; 2],
            equipped: 0,
        }
    }
}

pub struct Recipe {
    grid: Vec<u8>,
    output: u8,
    count: u32,
}

// Keep row and column offsets separate so moving a shape cannot wrap a row.
fn shape(grid: &[u8]) -> impl Iterator<Item = (usize, isize, u8)> + '_ {
    let width = if grid.len() == 4 { 2 } else { 3 };
    let first = grid.iter().position(|&id| id != 0).unwrap_or(0);
    grid.iter().enumerate().filter(|(_, id)| **id != 0).map(move |(i, &id)| {
        (i / width - first / width, (i % width) as isize - (first % width) as isize, id)
    })
}

fn matching_recipe<'a>(book: &'a [Recipe], grid: &[u8]) -> Option<&'a Recipe> {
    if !matches!(grid.len(), 4 | 9) {
        return None;
    }
    let matches = |r: &&Recipe| shape(&r.grid).eq(shape(grid));
    book.iter().find(|r| r.grid == grid)
        .or_else(|| book.iter().filter(|r| r.grid.len() == grid.len()).find(matches))
        .or_else(|| book.iter().filter(|r| r.grid.len() < grid.len()).find(matches))
}

pub fn recipes(text: &str) -> std::result::Result<Vec<Recipe>, String> {
    let mut book = Vec::new();
    for (index, line) in text.lines().enumerate() {
        let line = line.split('#').next().unwrap().trim();
        if line.is_empty() {
            continue;
        }
        let invalid = || format!("Invalid or duplicate survival recipe on line {}", index + 1);
        let parts: Vec<_> = line.split(':').map(str::trim).collect();
        let [cells, output, count] = parts.as_slice() else {
            return Err(invalid());
        };
        let grid = cells
            .split_whitespace()
            .map(str::parse::<u8>)
            .collect::<std::result::Result<Vec<_>, _>>()
            .map_err(|_| invalid())?;
        let output = output.parse::<u8>().map_err(|_| invalid())?;
        let count = count.parse::<u32>().map_err(|_| invalid())?;
        if !matches!(grid.len(), 4 | 9)
            || grid.iter().all(|&v| v == 0)
            || grid.iter().any(|&v| v != 0 && !placeable(v.into()))
            || !(1..=64).contains(&count)
            || !(placeable(output.into()) || (matches!(output, PICK | AXE) && count == 1))
            || book.iter().any(|r: &Recipe| r.grid == grid)
            || book.len() >= 128
        {
            return Err(invalid());
        }
        book.push(Recipe {
            grid,
            output,
            count,
        });
    }
    if book.is_empty() {
        return Err("No survival recipes".into());
    }
    Ok(book)
}

pub fn placeable(item: i32) -> bool {
    matches!(item, 1..=11 | 14..=15 | 17..=26 | 28..=64 | 66..=81 | 83..=89)
}

pub fn init(db: &Connection) -> Result<()> {
    db.execute_batch(
        "CREATE TABLE IF NOT EXISTS survival_inventory(
            guest_id TEXT PRIMARY KEY, carried TEXT NOT NULL, pack TEXT NOT NULL,
            pick INTEGER NOT NULL, axe INTEGER NOT NULL, equipped INTEGER NOT NULL);
         CREATE TABLE IF NOT EXISTS survival_chest(
            x INTEGER, y INTEGER, z INTEGER, contents TEXT NOT NULL, PRIMARY KEY(x,y,z));
         CREATE TABLE IF NOT EXISTS survival_home(
            guest_id TEXT PRIMARY KEY, x INTEGER NOT NULL, y INTEGER NOT NULL, z INTEGER NOT NULL);"
    )
}

fn encode(stacks: &Stacks) -> String {
    stacks
        .iter()
        .enumerate()
        .filter(|(_, n)| **n != 0)
        .map(|(i, n)| format!("{i}:{n}"))
        .collect::<Vec<_>>()
        .join(";")
}

fn decode(text: &str) -> Result<Stacks> {
    let mut stacks = [0; 256];
    for pair in text.split_terminator(';') {
        let (item, count) = pair.split_once(':').ok_or(rusqlite::Error::InvalidQuery)?;
        let item = item
            .parse::<u8>()
            .map_err(|_| rusqlite::Error::InvalidQuery)?;
        stacks[item as usize] = count.parse().map_err(|_| rusqlite::Error::InvalidQuery)?;
    }
    Ok(stacks)
}

pub fn save(db: &Connection, player: &Player) -> Result<()> {
    if let Some(guest) = &player.guest_id {
        let gear = &player.gear;
        db.execute(
            "INSERT OR REPLACE INTO survival_inventory(guest_id,carried,pack,pick,axe,equipped)
             VALUES (?1,?2,?3,?4,?5,?6)",
            params![
                guest,
                encode(&player.inventory),
                encode(&gear.pack),
                gear.tools[0],
                gear.tools[1],
                gear.equipped
            ],
        )?;
    }
    Ok(())
}

fn snapshot(player: &Player) -> String {
    let gear = &player.gear;
    format!(
        "SV,items,{},{},{},{},{}\n",
        encode(&player.inventory),
        encode(&gear.pack),
        gear.tools[0],
        gear.tools[1],
        gear.equipped
    )
}

// The state mutex spans validation, SQLite commit and fan-out. No session
// writes on disconnect or retains an older balance after another tab spends.
pub fn publish(state: &mut State, id: u32, next: &Player, ack: &str) {
    let packet = next
        .guest_id
        .as_ref()
        .map(|_| snapshot(next))
        .unwrap_or_default();
    for (&other, player) in &mut state.players {
        if id == other || (next.guest_id.is_some() && next.guest_id == player.guest_id) {
            player.inventory = next.inventory;
            player.gear = next.gear.clone();
            if other == id {
                if !ack.is_empty() || !packet.is_empty() {
                    send(player, format!("{ack}{packet}"));
                }
            } else {
                send(player, packet.clone());
            }
        }
    }
}

pub fn identify(state: &mut State, id: u32, guest: &str) -> Result<bool> {
    let Some(mut next) = state.players.get(&id).cloned() else {
        return Ok(false);
    };
    if let Some(saved) = &next.guest_id {
        if saved != guest {
            return Ok(false);
        }
    } else {
        let tx = state.db.transaction()?;
        let stored = tx
            .query_row(
                "SELECT carried,pack,pick,axe,equipped FROM survival_inventory WHERE guest_id=?",
                [guest],
                |r| {
                    Ok((
                        decode(&r.get::<_, String>(0)?)?,
                        Gear {
                            pack: decode(&r.get::<_, String>(1)?)?,
                            tools: [r.get(2)?, r.get(3)?],
                            equipped: r.get(4)?,
                        },
                    ))
                },
            )
            .optional()?;
        if let Some((carried, gear)) = stored {
            for (n, saved) in next.inventory.iter_mut().zip(carried) {
                *n = n.saturating_add(saved);
            }
            next.gear = gear;
        }
        next.guest_id = Some(guest.to_owned());
        save(&tx, &next)?;
        tx.commit()?;
        state.players.get_mut(&id).unwrap().guest_id = next.guest_id.clone();
    }
    let mut book = String::from("SV,book\n");
    for r in &state.recipes {
        let cells = r
            .grid
            .iter()
            .map(u8::to_string)
            .collect::<Vec<_>>()
            .join(":");
        book.push_str(&format!("SV,recipe,{cells},{},{}\n", r.output, r.count));
    }
    publish(state, id, &next, &book);
    Ok(true)
}

pub fn edit(next: &mut Player, previous: i32, w: i32, natural: bool, admin: bool) {
    if w != 0 {
        next.inventory[w as usize] -= 1;
        return;
    }
    if !(1..256).contains(&previous) {
        return;
    }
    let mut amount = 1;
    if !admin
        && natural
        && match next.gear.equipped {
            PICK => matches!(previous, 6 | 11 | 66),
            AXE => matches!(previous, 5 | 15 | 107..=109),
            _ => false,
        }
    {
        let remaining = &mut next.gear.tools[(next.gear.equipped - PICK) as usize];
        if *remaining > 0 {
            amount += 1;
            *remaining -= 1;
            if *remaining == 0 {
                next.gear.equipped = 0;
            }
        }
    }
    let drop = if next.guest_id.is_some() {
        match previous {
            107 | 108 => 5,
            109 => 15,
            _ => previous,
        }
    } else {
        previous
    };
    let n = &mut next.inventory[drop as usize];
    *n = n.saturating_add(amount);
}

pub fn occupied(db: &Connection, x: i32, y: i32, z: i32) -> Result<bool> {
    db.query_row(
        "SELECT EXISTS(SELECT 1 FROM survival_chest WHERE x=? AND y=? AND z=?)",
        [x, y, z],
        |r| r.get(0),
    )
}

fn station(db: &Connection, player: &Player, args: &[&str]) -> Result<Option<([i32; 3], i32)>> {
    let [x, y, z] = args else { return Ok(None) };
    let (Ok(x), Ok(y), Ok(z)) = (x.parse::<i32>(), y.parse::<i32>(), z.parse::<i32>()) else {
        return Ok(None);
    };
    let distance = [x, y, z]
        .iter()
        .zip(player.position)
        .map(|(&v, p)| (f64::from(v) - p).powi(2))
        .sum::<f64>();
    if !distance.is_finite() || distance > 36.0 {
        return Ok(None);
    }
    let w = db
        .query_row(
            "SELECT w FROM block WHERE p=? AND q=? AND x=? AND y=? AND z=?",
            [chunked(x), chunked(z), x, y, z],
            |r| r.get::<_, i32>(0),
        )
        .optional()?;
    Ok(w.filter(|w| matches!(*w, CHEST | BENCH))
        .map(|w| ([x, y, z], w)))
}

fn contents(db: &Connection, pos: [i32; 3]) -> Result<Stacks> {
    db.query_row(
        "SELECT contents FROM survival_chest WHERE x=? AND y=? AND z=?",
        pos,
        |r| decode(&r.get::<_, String>(0)?),
    )
    .optional()
    .map(|s| s.unwrap_or([0; 256]))
}

fn transfer(from: &mut Stacks, to: &mut Stacks, item: &str, count: &str, slots: usize) -> bool {
    let (Ok(i), Ok(n)) = (item.parse::<u8>(), count.parse::<u32>()) else {
        return false;
    };
    let i = i as usize;
    if i == 0
        || n == 0
        || n > from[i]
        || (slots != 0 && to[i] == 0 && to.iter().filter(|&&v| v != 0).count() >= slots)
    {
        return false;
    }
    let Some(total) = to[i].checked_add(n) else {
        return false;
    };
    if slots != 0 && total > 64 {
        return false;
    }
    from[i] -= n;
    to[i] = total;
    true
}

fn craft(player: &mut Player, r: &Recipe) -> bool {
    for &item in &r.grid {
        if item == 0 {
            continue;
        }
        let count = &mut player.inventory[item as usize];
        if *count == 0 {
            return false;
        }
        *count -= 1;
    }
    if matches!(r.output, PICK | AXE) {
        let durability = &mut player.gear.tools[(r.output - PICK) as usize];
        if *durability != -1 {
            return false;
        }
        *durability = if r.grid.len() == 4 { HAND_USES } else { USES };
        player.gear.equipped = r.output;
    } else {
        let n = &mut player.inventory[r.output as usize];
        let Some(total) = n.checked_add(r.count) else {
            return false;
        };
        *n = total;
    }
    true
}

pub fn command(state: &mut State, id: u32, args: &[&str]) -> Result<()> {
    let Some(mut next) = state.players.get(&id).cloned() else {
        return Ok(());
    };
    if next.guest_id.is_none() {
        send(&next, "SV,error,Waiting for browser identity.\n");
        return Ok(());
    }
    let tx = state.db.transaction()?;
    let mut reply = String::new();
    let valid = match args {
        ["open", coords @ ..] => {
            let (pos, w) = station(&tx, &next, coords)?.unwrap_or(([0; 3], 0));
            let [x, y, z] = pos;
            let stacks = if w == CHEST {
                encode(&contents(&tx, pos)?)
            } else {
                String::new()
            };
            let home = tx
                .query_row(
                    "SELECT x,y,z FROM survival_home WHERE guest_id=?",
                    [&next.guest_id],
                    |r| Ok([r.get::<_, i32>(0)?, r.get(1)?, r.get(2)?]),
                )
                .optional()?
                .map(|[a, b, c]| format!("{a} {b} {c}"))
                .unwrap_or_default();
            let [px, py, pz, ..] = next.position;
            send(&next, format!("SV,home,{home},{px:.0} {py:.0} {pz:.0}\nSV,station,{w},{x},{y},{z},{stacks}\n{}", snapshot(&next)));
            return Ok(());
        }
        ["home", coords @ ..] => {
            if let Some(([x, y, z], BENCH)) = station(&tx, &next, coords)? {
                tx.execute(
                    "INSERT OR REPLACE INTO survival_home(guest_id,x,y,z) VALUES(?,?,?,?)",
                    params![next.guest_id, x, y, z],
                )?;
                let [px, py, pz, ..] = next.position;
                reply = format!("SV,home,{x} {y} {z},{px:.0} {py:.0} {pz:.0}\n");
                true
            } else {
                false
            }
        }
        ["pack", item, n] => transfer(&mut next.inventory, &mut next.gear.pack, item, n, 16),
        ["unpack", item, n] => transfer(&mut next.gear.pack, &mut next.inventory, item, n, 0),
        [op @ ("put" | "take"), item, n, coords @ ..] => {
            if let Some((pos, CHEST)) = station(&tx, &next, coords)? {
                let mut chest = contents(&tx, pos)?;
                let moved = if *op == "put" {
                    transfer(&mut next.inventory, &mut chest, item, n, 32)
                } else {
                    transfer(&mut chest, &mut next.inventory, item, n, 0)
                };
                if moved {
                    let [x, y, z] = pos;
                    let stacks = encode(&chest);
                    if stacks.is_empty() {
                        tx.execute("DELETE FROM survival_chest WHERE x=? AND y=? AND z=?", pos)?;
                    } else {
                        tx.execute(
                            "INSERT OR REPLACE INTO survival_chest(x,y,z,contents) VALUES(?,?,?,?)",
                            params![x, y, z, stacks],
                        )?;
                    }
                    reply = format!("SV,station,{CHEST},{x},{y},{z},{stacks}\n");
                }
                moved
            } else {
                false
            }
        }
        ["craft", cells, coords @ ..] => {
            let grid = cells
                .split(':')
                .map(str::parse::<u8>)
                .collect::<std::result::Result<Vec<_>, _>>();
            if let Some((r, size)) = grid
                .ok()
                .and_then(|g| matching_recipe(&state.recipes, &g).map(|r| (r, g.len())))
            {
                let allowed = if size == 4 {
                    coords.is_empty()
                } else {
                    matches!(station(&tx, &next, coords)?, Some((_, BENCH)))
                };
                allowed && craft(&mut next, r)
            } else {
                false
            }
        }
        ["equip", "0"] => {
            next.gear.equipped = 0;
            true
        }
        [op @ ("equip" | "repair"), tool @ ("240" | "241")] => {
            let i = usize::from(*tool == "241");
            let durability = &mut next.gear.tools[i];
            if *op == "equip" && *durability > 0 {
                next.gear.equipped = PICK + i as u8;
                true
            } else if *op == "repair"
                && (0..USES).contains(durability)
                && next.inventory[6] >= 2
                && next.inventory[8] >= 1
            {
                next.inventory[6] -= 2;
                next.inventory[8] -= 1;
                *durability = USES;
                true
            } else {
                false
            }
        }
        _ => false,
    };
    if !valid {
        send(
            &next,
            "SV,error,Check ingredients or space and refresh nearby stations.\n",
        );
        return Ok(());
    }
    save(&tx, &next)?;
    tx.commit()?;
    publish(state, id, &next, &reply);
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{block_edit, damage_player, handle_command, tests::setup, PLAYER_LIVES};

    #[test]
    fn shared_guest_spends_once_and_only_committed_edits_are_acknowledged() {
        let (server, first, second) = setup();
        let guest = format!("G,{}", "a".repeat(64));
        handle_command(&server, 1, &guest).unwrap();
        block_edit(&server, 1, 0, 1, 0, 0).unwrap();
        handle_command(&server, 2, &guest).unwrap();
        handle_command(&server, 2, &guest).unwrap();
        let address = "bitcoincash:zqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqweyg7usz";
        handle_command(&server, 2, &format!("W,{address}")).unwrap();
        handle_command(&server, 2, "W,").unwrap();
        assert_eq!(server.state.lock().unwrap().players[&2].inventory[6], 1);
        let packets = String::from_utf8(first.try_iter().flatten().collect()).unwrap();
        assert!(packets.contains("I,6\nSV,items,6:1,"));
        server
            .state
            .lock()
            .unwrap()
            .db
            .execute_batch(
                "CREATE TRIGGER reject_edit BEFORE INSERT ON block
             BEGIN SELECT RAISE(ABORT, 'rollback'); END;",
            )
            .unwrap();
        assert!(block_edit(&server, 1, 0, 1, 0, 6).is_err());
        assert!(first.try_recv().is_err());
        {
            let state = server.state.lock().unwrap();
            assert_eq!(state.players[&1].inventory[6], 1);
            let saved: String = state
                .db
                .query_row("SELECT carried FROM survival_inventory", [], |r| r.get(0))
                .unwrap();
            assert_eq!(saved, "6:1");
            state.db.execute_batch("DROP TRIGGER reject_edit").unwrap();
        }
        server
            .state
            .lock()
            .unwrap()
            .players
            .get_mut(&1)
            .unwrap()
            .position[1] = 200.0;
        block_edit(&server, 2, 0, 1, 0, 6).unwrap();
        block_edit(&server, 1, 0, 200, 0, 6).unwrap();
        let accepted = String::from_utf8(second.try_iter().flatten().collect()).unwrap();
        assert!(accepted.contains("J,0,1,0,6,1\nSV,items,,,"));
        let rejected = String::from_utf8(first.try_iter().flatten().collect()).unwrap();
        assert!(rejected.contains("SV,items,,,"));
        assert!(rejected.contains("J,0,200,0,6,0\n"));
        assert_eq!(server.state.lock().unwrap().players[&1].inventory[6], 0);
    }

    #[test]
    fn backpack_limits_and_death_apply_to_every_session() {
        let (server, _first, _second) = setup();
        let guest = format!("G,{}", "b".repeat(64));
        server
            .state
            .lock()
            .unwrap()
            .players
            .get_mut(&1)
            .unwrap()
            .inventory[32..49]
            .fill(65);
        handle_command(&server, 1, &guest).unwrap();
        for i in 32..49 {
            handle_command(&server, 1, &format!("SV,pack,{i},64")).unwrap();
        }
        handle_command(&server, 1, "SV,pack,32,1").unwrap();
        handle_command(&server, 2, &guest).unwrap();
        {
            let mut state = server.state.lock().unwrap();
            assert_eq!(state.players[&2].inventory[32], 1);
            assert_eq!(state.players[&2].inventory[48], 65);
            damage_player(&mut state, 1, PLAYER_LIVES, b"ZD\n").unwrap();
            assert_eq!(state.players[&2].inventory, [0; 256]);
            let saved: String = state
                .db
                .query_row("SELECT carried FROM survival_inventory", [], |r| r.get(0))
                .unwrap();
            assert_eq!(saved, "");
        }
        handle_command(&server, 2, "SV,unpack,32,64").unwrap();
        handle_command(&server, 1, "SV,unpack,32,64").unwrap();
        assert_eq!(server.state.lock().unwrap().players[&1].inventory[32], 64);
    }

    #[test]
    fn chest_rechecks_block_range_and_balance_and_rolls_back_both_sides() {
        let (server, _first, _second) = setup();
        {
            let mut state = server.state.lock().unwrap();
            let a = state.players.get_mut(&1).unwrap();
            a.position[1] = 200.0;
            a.inventory[14] = 1;
            a.inventory[8] = 2;
        }
        handle_command(&server, 1, &format!("G,{}", "1".repeat(64))).unwrap();
        handle_command(&server, 2, &format!("G,{}", "2".repeat(64))).unwrap();
        block_edit(&server, 1, 1, 200, 0, 14).unwrap();
        let put = "SV,put,8,2,1,200,0";
        let take = "SV,take,8,2,1,200,0";
        server
            .state
            .lock()
            .unwrap()
            .db
            .execute_batch(
                "CREATE TRIGGER reject_save BEFORE INSERT ON survival_inventory
             BEGIN SELECT RAISE(ABORT, 'rollback'); END;",
            )
            .unwrap();
        assert!(handle_command(&server, 1, put).is_err());
        {
            let state = server.state.lock().unwrap();
            assert!(!occupied(&state.db, 1, 200, 0).unwrap());
            assert_eq!(state.players[&1].inventory[8], 2);
            state.db.execute_batch("DROP TRIGGER reject_save").unwrap();
        }
        handle_command(&server, 1, put).unwrap();
        block_edit(&server, 1, 1, 200, 0, 0).unwrap();
        handle_command(&server, 2, take).unwrap();
        {
            let mut state = server.state.lock().unwrap();
            assert_eq!(state.players[&2].inventory[8], 0);
            assert_eq!(state.players[&1].inventory[14], 0);
            state.players.get_mut(&2).unwrap().position[1] = 200.0;
        }
        handle_command(&server, 2, take).unwrap();
        handle_command(&server, 1, take).unwrap();
        block_edit(&server, 1, 1, 200, 0, 0).unwrap();
        handle_command(&server, 2, put).unwrap();
        let state = server.state.lock().unwrap();
        assert_eq!(state.players[&1].inventory[14], 1);
        assert_eq!(state.players[&1].inventory[8], 0);
        assert_eq!(state.players[&2].inventory[8], 2);
        assert!(!occupied(&state.db, 1, 200, 0).unwrap());
    }

    #[test]
    fn hand_tools_consume_materials_once_and_wear_out() {
        let (server, _first, _second) = setup();
        handle_command(&server, 1, &format!("G,{}", "d".repeat(64))).unwrap();
        server
            .state
            .lock()
            .unwrap()
            .players
            .get_mut(&1)
            .unwrap()
            .inventory[6] = 4;
        for _ in 0..2 {
            handle_command(&server, 1, "SV,craft,6:6:0:0").unwrap();
        }
        let mut state = server.state.lock().unwrap();
        let p = state.players.get_mut(&1).unwrap();
        assert_eq!(p.inventory[6], 2);
        assert_eq!(p.gear.equipped, AXE);
        let logs = p.inventory[5];
        for _ in 0..9 {
            edit(p, 5, 0, true, false);
        }
        assert_eq!(p.inventory[5], logs + 17);
        assert_eq!(p.gear.equipped, 0);
    }

    #[test]
    fn recipes_slide_without_wrapping_rotating_or_changing_materials() {
        let book = recipes(DEFAULT_RECIPES).unwrap();
        let output = |grid: &[u8]| matching_recipe(&book, grid).map(|r| r.output);
        assert_eq!(output(&[0, 0, 0, 5]), Some(8));
        assert_eq!(output(&[0, 0, 0, 0, 0, 5, 0, 0, 7]), Some(4));
        assert_eq!(output(&[0, 6, 6, 0]), None);
        assert_eq!(output(&[7, 0, 5, 0]), None);
        assert_eq!(output(&[5, 0, 7, 8]), None);
        assert_eq!(output(&[5]), None);
    }

    #[test]
    fn shaped_recipes_require_materials_and_a_real_bench_and_tools_wear_only_on_bonus_drops() {
        assert!(recipes("0 0 0 0 : 8 : 4").is_err());
        assert!(recipes("5 0 0 0 : 8 : 4\n5 0 0 0 : 6 : 1").is_err());
        let (server, _first, _second) = setup();
        {
            let mut state = server.state.lock().unwrap();
            let p = state.players.get_mut(&1).unwrap();
            p.inventory[5] = 2;
            p.inventory[6] = 5;
            p.position[1] = 200.0;
        }
        handle_command(&server, 1, &format!("G,{}", "c".repeat(64))).unwrap();
        let run = |cmd| handle_command(&server, 1, cmd).unwrap();
        run("SV,craft,0:0:0:5");
        assert_eq!(server.state.lock().unwrap().players[&1].inventory[8], 4);
        run("SV,craft,5:0:0:0");
        run("SV,craft,8:8:8:8");
        run("SV,craft,5:0:0:0");
        let pick = "SV,craft,6:6:6:0:8:0:0:8:0,1,200,0";
        run(pick);
        assert_eq!(server.state.lock().unwrap().players[&1].inventory[6], 5);
        block_edit(&server, 1, 1, 200, 0, 53).unwrap();
        run("SV,home,1,200,0");
        run(pick);
        run(pick);
        {
            let mut state = server.state.lock().unwrap();
            let p = state.players.get_mut(&1).unwrap();
            assert_eq!(p.inventory[6], 2);
            assert_eq!(p.inventory[8], 2);
            assert_eq!(p.gear.tools[0], USES);
            edit(p, 6, 0, false, false);
            edit(p, 6, 0, true, true);
            edit(p, 83, 0, true, false);
            assert_eq!(p.gear.tools[0], USES);
            p.gear.tools[0] = 1;
            edit(p, 6, 0, true, false);
            assert_eq!(p.inventory[6], 6);
            assert_eq!(p.gear.equipped, 0);
        }
        run("SV,equip,240");
        assert_eq!(server.state.lock().unwrap().players[&1].gear.equipped, 0);
        run("SV,repair,240");
        run("SV,repair,240");
        run("SV,equip,240");
        block_edit(&server, 1, 1, 200, 0, 0).unwrap();
        let state = server.state.lock().unwrap();
        assert_eq!(state.players[&1].inventory[6], 4);
        assert_eq!(state.players[&1].gear.equipped, PICK);
        assert_eq!(
            state
                .db
                .query_row("SELECT count(*) FROM survival_home", [], |r| r
                    .get::<_, i32>(0))
                .unwrap(),
            0
        );
    }
}
