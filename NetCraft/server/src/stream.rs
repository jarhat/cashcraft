use super::*;
use std::fmt::Write as _;
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};

type Cell = (i32, i32);
const SIDE: f64 = (CHUNK_SIZE * 2) as f64;
const REFRESH: u64 = 10;
const MAX_CHUNKS: usize = 20_000;
pub static FEED_FAILURES: AtomicU64 = AtomicU64::new(0);
static CHUNKS: AtomicU64 = AtomicU64::new(0);
static CACHE_HITS: AtomicU64 = AtomicU64::new(0);

// Only complete local-baseline replies are reusable. Row-id deltas and
// snapshots containing in-flight liquid propagation bypass this cache.
#[derive(Default)]
pub struct Snapshots {
    saved: HashMap<Cell, Vec<u8>>,
    order: VecDeque<Cell>,
    bytes: usize,
}

impl Snapshots {
    pub fn get(&self, cell: Cell) -> Option<&[u8]> {
        let data = self.saved.get(&cell)?;
        CACHE_HITS.fetch_add(1, Relaxed);
        Some(data)
    }

    pub fn store(&mut self, cell: Cell, data: &str) {
        const LIMIT: usize = 8 * 1024 * 1024;
        if data.len() > LIMIT {
            return;
        }
        while self.saved.len() >= 512 || self.bytes + data.len() > LIMIT {
            let oldest = self.order.pop_front().unwrap();
            self.bytes -= self.saved.remove(&oldest).unwrap().len();
        }
        self.bytes += data.len();
        self.saved.insert(cell, data.as_bytes().to_vec());
        self.order.push_back(cell);
    }

    pub fn dirty(&mut self, cell: Cell) {
        if let Some(stale) = self.saved.remove(&cell) {
            self.bytes -= stale.len();
            self.order.retain(|c| *c != cell);
        }
    }
}

fn region(x: f64, z: f64) -> Cell {
    ((x / SIDE).floor() as i32, (z / SIDE).floor() as i32)
}

fn nearby((x, z): Cell) -> impl Iterator<Item = Cell> {
    (x - 1..=x + 1).flat_map(move |p| (z - 1..=z + 1).map(move |q| (p, q)))
}

fn within(position: &[f64; 5], x: f64, z: f64, radius: f64) -> bool {
    (position[0] - x).powi(2) + (position[2] - z).powi(2) < radius * radius
}

#[derive(Default)]
pub struct Regions {
    cursors: BTreeMap<Cell, usize>,
    next: usize,
}

pub struct Changes {
    transition: bool,
    pub moved: HashSet<u32>,
    departed: HashSet<u32>,
}

impl Changes {
    pub fn new(transition: bool) -> Self {
        Self {
            transition,
            moved: HashSet::new(),
            departed: HashSet::new(),
        }
    }
}

impl Regions {
    // Share the movement budget between active regions instead of letting a busy
    // spawn island starve wildlife around distant explorers.
    pub fn schedule(
        &mut self,
        animals: &mut Vec<Animal>,
        feed: &ChainFeed,
        positions: &[[f64; 5]],
        changes: &mut Changes,
    ) -> Vec<usize> {
        let mut watchers = HashMap::<Cell, Vec<_>>::new();
        for p in positions {
            for cell in nearby(region(p[0], p[2])) {
                watchers.entry(cell).or_default().push(p);
            }
        }
        animals.retain(|a| {
            if a.wildlife.is_none() && !feed.contains_key(&a.txid) {
                changes.departed.insert(a.id);
                return false;
            }
            watchers
                .get(&region(a.x, a.z))
                .is_some_and(|ps| ps.iter().any(|p| within(p, a.x, a.z, SIDE)))
        });
        let mut groups = BTreeMap::<Cell, Vec<usize>>::new();
        for (index, a) in animals.iter().enumerate() {
            groups.entry(region(a.x, a.z)).or_default().push(index);
        }
        self.cursors.retain(|cell, _| groups.contains_key(cell));
        let mut queue = VecDeque::new();
        for (cell, indices) in groups {
            let cursor = self.cursors.entry(cell).or_default();
            *cursor %= indices.len();
            queue.push_back((cell, indices, 0));
        }
        let count = queue.len().max(1);
        queue.rotate_left(self.next % count);
        let mut moves = Vec::with_capacity(ANIMAL_MOVES_PER_TICK);
        while moves.len() < ANIMAL_MOVES_PER_TICK {
            let Some((cell, indices, used)) = queue.pop_front() else {
                break;
            };
            let cursor = self.cursors.get_mut(&cell).unwrap();
            moves.push(indices[*cursor]);
            *cursor = (*cursor + 1) % indices.len();
            if used + 1 < indices.len() {
                queue.push_back((cell, indices, used + 1));
            }
        }
        self.next = (self.next + moves.len()) % count;
        moves
    }
}

#[derive(Default)]
pub struct View {
    pub radius: u32,
    pub observers: [u32; 2],
    pub chunks: HashSet<Cell>,
    animals: HashSet<u32>,
}

impl View {
    pub fn subscribe(&mut self, chunk: Cell) {
        CHUNKS.fetch_add(1, Relaxed);
        if self.radius != 0 && self.chunks.len() < MAX_CHUNKS {
            self.chunks.insert(chunk);
        }
    }

    fn cameras<'a>(
        &'a self,
        player: &'a Player,
        players: &'a HashMap<u32, Player>,
    ) -> impl Iterator<Item = &'a [f64; 5]> {
        std::iter::once(&player.position).chain(
            self.observers
                .iter()
                .filter_map(|id| players.get(id).map(|p| &p.position)),
        )
    }
}

pub fn join(state: &State, position: &[f64; 5], snapshot: &mut String) -> View {
    let mut view = View::default();
    for a in &state.animals {
        if within(position, a.x, a.z, SIDE) {
            a.append_update(&state.mempool, snapshot);
            view.animals.insert(a.id);
        }
    }
    view
}

pub fn sync_animals(state: &mut State, changes: &Changes) {
    let mut regions = HashMap::<Cell, Vec<&Animal>>::new();
    for a in &state.animals {
        regions.entry(region(a.x, a.z)).or_default().push(a);
    }
    for (&id, player) in &state.players {
        let view = state.views.entry(id).or_default();
        let mut visible = HashSet::with_capacity(view.animals.len());
        let mut packet = String::new();
        for p in view.cameras(player, &state.players) {
            for cell in nearby(region(p[0], p[2])) {
                let Some(group) = regions.get(&cell) else {
                    continue;
                };
                for a in group {
                    if !within(p, a.x, a.z, SIDE) || !visible.insert(a.id) {
                        continue;
                    }
                    let refresh = (state.animal_tick + u64::from(a.id)) % REFRESH == 0;
                    if changes.transition
                        || !view.animals.contains(&a.id)
                        || refresh
                        || (view.radius == 0 && changes.moved.contains(&a.id))
                    {
                        a.append_update(&state.mempool, &mut packet);
                    } else if changes.moved.contains(&a.id) {
                        packet.push_str(&a.message());
                    }
                }
            }
        }
        for old in view.animals.difference(&visible) {
            if view.radius != 0 && changes.departed.contains(old) {
                writeln!(packet, "MC,{old}").unwrap();
            }
            writeln!(packet, "MD,{old}").unwrap();
        }
        view.animals = visible;
        if !packet.is_empty() {
            send(player, packet);
        }
    }
}

pub fn send_animal(state: &State, a: &Animal) {
    let mut packet = String::new();
    a.append_update(&state.mempool, &mut packet);
    for (&id, player) in &state.players {
        if state
            .views
            .get(&id)
            .is_some_and(|v| v.animals.contains(&a.id))
            || within(&player.position, a.x, a.z, SIDE)
        {
            send(player, packet.as_bytes());
        }
    }
}

pub fn apply_feed(state: &mut State, feed: ChainFeed) {
    let old = std::mem::replace(&mut state.mempool, feed);
    if old.len() != state.mempool.len() {
        broadcast(state, None, &format!("WX,{},0\n", state.mempool.len()));
    }
    let mut changed = Vec::new();
    for a in &mut state.animals {
        if a.wildlife.is_none()
            && state.mempool.contains_key(&a.txid)
            && old.get(&a.txid) != state.mempool.get(&a.txid)
        {
            let now = world_time();
            let previous = mob_stats(&old, &a.txid, now).health;
            let health = mob_stats(&state.mempool, &a.txid, now).health;
            if a.health > 0 {
                a.health = health
                    .saturating_sub(previous.saturating_sub(a.health))
                    .max(1);
            }
            let mut data = String::new();
            a.append_update(&state.mempool, &mut data);
            changed.push((a.id, data));
        }
    }
    if changed.is_empty() {
        return;
    }
    for (&id, view) in &state.views {
        let mut data = String::new();
        for (animal, update) in &changed {
            if view.animals.contains(animal) {
                data.push_str(update);
            }
        }
        if !data.is_empty() {
            send(&state.players[&id], data);
        }
    }
}

pub fn world(state: &State, except: Option<u32>, area: impl Fn(Cell) -> bool, data: &str) {
    for (&id, player) in &state.players {
        if Some(id) != except
            && state
                .views
                .get(&id)
                .is_none_or(|v| v.radius == 0 || v.chunks.iter().copied().any(&area))
        {
            send(player, data.as_bytes());
        }
    }
}

pub fn position(state: &State, id: u32, previous: [f64; 5]) {
    let [x, y, z, rx, ry] = state.players[&id].position;
    let update = format!("P,{id},{x},{y},{z},{rx},{ry}\n");
    for (&recipient, player) in &state.players {
        if recipient == id {
            continue;
        }
        if state.views.get(&recipient).is_none_or(|v| {
            let range = f64::from((v.radius + 3) * CHUNK_SIZE as u32);
            v.radius == 0
                || v.cameras(player, &state.players)
                    .any(|p| within(p, x, z, range) || within(p, previous[0], previous[2], range))
        }) {
            send(player, update.as_bytes());
        }
    }
    if region(x, z) != region(previous[0], previous[2]) {
        roster(state, id);
    }
}

// Keep the global roster for chat and spectator selection. Refresh positions on
// region crossings so stationary players reappear without having to move.
pub fn roster(state: &State, id: u32) {
    if !state.views.get(&id).is_some_and(|v| v.radius != 0) {
        return;
    }
    let mut packet = String::new();
    for (&other, player) in &state.players {
        if id == other {
            continue;
        }
        let [x, y, z, rx, ry] = player.position;
        writeln!(packet, "P,{other},{x},{y},{z},{rx},{ry}").unwrap();
    }
    if !packet.is_empty() {
        send(&state.players[&id], packet);
    }
}

pub fn report(state: &State, elapsed: Duration) {
    let pending = state
        .mempool
        .values()
        .filter(|tx| tx.as_ref().is_none_or(|t| t.kind == "unknown"))
        .count();
    eprintln!("NetCraft metrics players={} regions={} mobs={} mempool={} pending={} tick_ms={} chunks={} cached={} raw_bytes={} wire_bytes={} feed_errors={}",
        state.players.len(), state.regions.cursors.len(), state.animals.len(), state.mempool.len(),
        pending, elapsed.as_millis(), CHUNKS.swap(0, Relaxed), CACHE_HITS.swap(0, Relaxed), packet::RAW_BYTES.swap(0, Relaxed),
        packet::WIRE_BYTES.swap(0, Relaxed), FEED_FAILURES.swap(0, Relaxed));
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::tests::setup;

    fn mob(id: u32, x: f64) -> Animal {
        Animal {
            id,
            x,
            y: 200.5,
            z: 0.0,
            txid: format!("{id:064x}"),
            heading: 0,
            health: 3,
            wildlife: None,
        }
    }

    #[test]
    fn filters_by_camera_and_recovers_on_reentry_or_periodic_refresh() {
        let (server, one, two) = setup();
        let mut state = server.state.lock().unwrap();
        state.players.get_mut(&2).unwrap().position[0] = 200.0;
        for id in [1, 2] {
            state.views.entry(id).or_default().radius = 4;
        }
        let a = mob(7, -1.0);
        state.mempool.insert(
            a.txid.clone(),
            Some(TxDetails {
                bytes: 280,
                kind: "bch",
                outputs: Some((1000, "-".into())),
                traits: None,
            }),
        );
        state.animals.push(a);
        let mut changes = Changes::new(false);
        sync_animals(&mut state, &changes);
        let snapshot = one.try_recv().unwrap();
        assert!(String::from_utf8_lossy(&snapshot).contains("\nMT,7,280,bch,"));
        assert!(two.try_recv().is_err());
        changes.moved.insert(7);
        sync_animals(&mut state, &changes);
        assert_eq!(
            one.try_recv().unwrap(),
            state.animals[0].message().as_bytes()
        );
        changes.moved.clear();
        state.animal_tick = 3;
        sync_animals(&mut state, &changes);
        assert_eq!(one.try_recv().unwrap(), snapshot);
        state.animal_tick += 1;
        state.views.get_mut(&2).unwrap().observers = [1, 1];
        sync_animals(&mut state, &changes);
        assert_eq!(two.try_recv().unwrap(), snapshot);
        state.views.get_mut(&2).unwrap().observers = [0, 0];
        sync_animals(&mut state, &changes);
        assert_eq!(two.try_recv().unwrap(), b"MD,7\n");
        state.players.get_mut(&2).unwrap().position[0] = 0.0;
        sync_animals(&mut state, &changes);
        assert_eq!(two.try_recv().unwrap(), snapshot);
        state.mempool.clear();
        update_departures(&mut state, &mut changes);
        assert_eq!(two.try_recv().unwrap(), b"MC,7\nMD,7\n");
    }

    fn update_departures(state: &mut State, changes: &mut Changes) {
        state
            .regions
            .schedule(&mut state.animals, &state.mempool, &[], changes);
        sync_animals(state, changes);
    }

    #[test]
    fn regional_scheduler_gives_distant_herds_a_turn_and_rotates_busy_cells() {
        let mut animals: Vec<_> = (1..=200).map(|id| mob(id, -2.0)).collect();
        animals.push(mob(201, 200.0));
        let feed = animals.iter().map(|a| (a.txid.clone(), None)).collect();
        let mut regions = Regions::default();
        let positions = [[0.0; 5], [200.0, 0.0, 0.0, 0.0, 0.0]];
        let mut seen = HashSet::new();
        for _ in 0..2 {
            let moves = regions.schedule(&mut animals, &feed, &positions, &mut Changes::new(false));
            assert_eq!(moves.len(), ANIMAL_MOVES_PER_TICK);
            assert!(moves.contains(&200));
            seen.extend(moves);
        }
        assert_eq!(seen.len(), 201);
    }

    #[test]
    fn chunk_unsubscribe_is_local_and_mirrored_snapshots_are_invalidated() {
        let (server, one, two) = setup();
        handle_command(&server, 2, "VS,4,0,0").unwrap();
        for p in [-1, 0] {
            chunk_response(&server, 2, p, 0, -1).unwrap();
            assert!(server.state.lock().unwrap().snapshots.get((p, 0)).is_some());
        }
        handle_command(&server, 2, "CU,0,0").unwrap();
        two.try_iter().for_each(drop);
        {
            let mut state = server.state.lock().unwrap();
            let player = state.players.get_mut(&1).unwrap();
            player.position = [0.0, 210.0, 1.0, 0.0, 0.0];
            player.inventory[6] = 1;
        }
        block_edit(&server, 1, 0, 210, 1, 6).unwrap();
        assert!(String::from_utf8_lossy(&two.try_recv().unwrap()).contains("B,-1,0,0,210,1,-6"));
        assert_eq!(one.try_recv().unwrap(), b"J,0,210,1,6,1\n");
        for p in [-1, 0] {
            assert!(server.state.lock().unwrap().snapshots.get((p, 0)).is_none());
        }
        handle_command(&server, 2, "CU,-1,0").unwrap();
        sign_edit(&server, 1, 0, 210, 1, 0, "Home").unwrap();
        assert!(two.try_recv().is_err());
        chunk_response(&server, 2, 0, 0, -1).unwrap();
        assert!(String::from_utf8_lossy(&two.try_recv().unwrap()).contains("S,0,0,0,210,1,0,Home"));
    }
}
