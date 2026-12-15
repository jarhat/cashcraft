import argparse
import re
import random
import socket
import threading
from heapq import heappop, heappush
from queue import Empty, Queue
from time import monotonic
from world import World
from math import atan2, dist, floor, hypot
from worksites import FLOOR, SITES, worksite

CHUNK_SIZE = 32

MATERIALS = {   0: 'EMPTY', 
                1: 'GRASS', 
                2: 'SAND', 
                3: 'STONE', 
                4: 'BRICK', 
                5: 'WOOD', 
                6: 'CEMENT', 
                7: 'DIRT', 
                8: 'PLANK', 
                9: 'SNOW', 
                10: 'GLASS', 
                11: 'COBBLE', 
                12: 'LIGHT_STONE', 
                13: 'DARK_STONE', 
                14: 'CHEST', 
                15: 'LEAVES', 
                16: 'CLOUD', 
                17: 'TALL_GRASS',
                18: 'YELLOW_FLOWER', 
                19: 'RED_FLOWER', 
                20: 'PURPLE_FLOWER', 
                21: 'SUN_FLOWER', 
                22: 'WHITE_FLOWER', 
                23: 'BLUE_FLOWER', 
                32: 'COLOR_00', 
                33: 'COLOR_01', 
                34: 'COLOR_02', 
                35: 'COLOR_03', 
                36: 'COLOR_04', 
                37: 'COLOR_05', 
                38: 'COLOR_06', 
                39: 'COLOR_07', 
                40: 'COLOR_08', 
                41: 'COLOR_09', 
                42: 'COLOR_10', 
                43: 'COLOR_11', 
                44: 'COLOR_12', 
                45: 'COLOR_13', 
                46: 'COLOR_14', 
                47: 'COLOR_15', 
                48: 'COLOR_16', 
                49: 'COLOR_17', 
                50: 'COLOR_18', 
                51: 'COLOR_19', 
                52: 'COLOR_20', 
                53: 'COLOR_21', 
                54: 'COLOR_22', 
                55: 'COLOR_23', 
                56: 'COLOR_24', 
                57: 'COLOR_25', 
                58: 'COLOR_26', 
                59: 'COLOR_27', 
                60: 'COLOR_28', 
                61: 'COLOR_29', 
                62: 'COLOR_30', 
                63: 'COLOR_31'}

PLANTS = dict([(x,MATERIALS[x]) for x in range(17,24)])

class TwoWayDict(dict):
    def __init__(self, d={}):
        super(TwoWayDict, self).__init__()
        for key, value in d.items():
            self[key] = value
    def __setitem__(self, key, value):
        if key in self:
            del self[key]
        if value in self:
            del self[value]
        dict.__setitem__(self, key, value)
        dict.__setitem__(self, value, key)

    def __delitem__(self, key):
        dict.__delitem__(self, self[key])
        dict.__delitem__(self, key)

    def __len__(self):
        return int(dict.__len__(self) / 2)

MATERIALS = TwoWayDict(MATERIALS)
PLANTS = TwoWayDict(PLANTS) 

def material(x):
    return x if isinstance(x,int) else MATERIALS[x]


def thread(f):
    def run(*k, **kw):
        t = threading.Thread(target=f, args=k, kwargs=kw, daemon=True)
        t.start()
        return t
    return run

def chunked(x):
    return int(floor(round(x) / CHUNK_SIZE))

class Player(object):
    def __init__(self, id=None, nick=None, position=None):
        self.position = position or [0.0]*5
        self.id = id
        self.nick = nick
    def __repr__(self):
        return '<Player id=%s "%s">' % (self.id, self.nick)
    def __str__(self):
        return repr(self)

class CraftBot(object):
    guard = False

    def __init__(self, host='localhost', port=4080, nick=None):
        self.lock = threading.RLock()
        self.chunk_received = threading.Condition(self.lock)
        self.closed = False
        self.write_lock = threading.Lock()
        self.host = host
        self.port = port
        self.nick = nick or type(self).__name__
        if not re.fullmatch(r'[A-Za-z0-9_]{1,24}', self.nick):
            raise ValueError('Nickname must be 1-24 ASCII letters, digits or underscores')
        self.handlers = {
            'T' : self.handle_talk,
            'CH': self.handle_chat,
            'K' : self.handle_key,
            'B' : self.handle_block,
            'I' : self.handle_collection,
            'J' : self.handle_placement,
            'ZN': self.handle_night,
            'WG': self.handle_terrain,
            'M' : self.handle_mob,
            'MD': self.handle_mob_removed,
            'C' : self.handle_chunk,
            'U' : self.handle_you,
            'P' : self.handle_position,
            'N' : self.handle_nick,
            'D' : self.handle_disconnect,
            'S' : self.handle_sign,
            'R' : self.handle_redraw
        }
        self.players = {}
        self.world = World()
        self.id = None
        self.handler_queue = Queue()
        self.loaded_chunks = set()
        self.loading_chunks = set()
        self.spawn = None
        self.spawn_revision = 0
        self.walk_random = random.Random(self.nick)
        self.night = False
        self.zombies = {}
        self.sites = None
        self.digging = None
        self.collecting = None
        self.placing = None
        self.carrying = None


    def send(self, command):
        if '\n' in command or '\r' in command:
            raise ValueError('Expected a single protocol line')
        with self.write_lock:
            self.socket.sendall((command + '\n').encode('utf-8'))

    # Commands the player can do
    def talk(self, text):
        self.send('T,%s' % text)
    def add_block(self, x,y,z, type, check=True):
        existing_block = self.get_block(x,y,z)
        if not check or not existing_block:
            self.send('B,%d,%d,%d,%d' % (x,y,z,type))
    def remove_block(self, x,y,z):
        self.send('B,%d,%d,%d,0' % (x,y,z))
    def get_block(self,x,y,z):
        p,q = chunked(x),chunked(z)
        return self.synced_chunk(p,q).get((x,y,z),0)

    def synced_chunk(self, p, q):
        with self.chunk_received:
            if (p,q) not in self.world.cache or (p,q) not in self.loaded_chunks:
                self.loaded_chunks.discard((p,q))
                self.loading_chunks.add((p,q))
                self.request_chunk(p,q)
                if not self.chunk_received.wait_for(
                    lambda: (p,q) in self.loaded_chunks or self.closed, timeout=30
                ):
                    raise TimeoutError(f'No response for chunk {p},{q}')
                if self.closed:
                    raise ConnectionError('Server disconnected')
            return self.world.get_chunk(p,q)
    def add_sign(self, x,y,z, face, text):
        self.send('S,%d,%d,%d,%d,%s' % (x,y,z,face,text))
    def remove_sign(self, x,y,z, face):
        self.add_sign(x,y,z,face,'')
    def move_player(self, x=None,y=None,z=None, rx=None, ry=None):
        position = tuple(old if new is None else new for old, new in
                         zip(self.player.position, (x,y,z,rx,ry)))
        self.send('P,%f,%f,%f,%f,%f' % position)
        self.player.position = position
    def get_player(self, nick):
        for player in self.players.values():
            if player.id == nick or player.nick == nick:
                return player
    def request_chunk(self, p,q):
        self.send('C,%d,%d,0' % (p,q))

    @property
    def ready(self):
        return self.player != None

    @property
    def player(self):
        return self.players.get(self.id, None)

    def handle_command(self, command):
        args = command.rstrip('\r\n').split(',')
        if args:
            cmd = args[0]
            handler = self.handlers.get(cmd)
            if handler is None:
                return
            event = handler(*args)
            if event is not None:
                self.handler_queue.put(event)

    def handle_talk(self, *args):
        if args[1:] == ('Invalid block edit.',):
            self.collecting = None
        return self.on_talk, (','.join(args[1:]),)

    def handle_collection(self, _, item):
        with self.lock:
            if self.collecting:
                source, target, expected = self.collecting
                self.collecting = None
                self.cache_edit(source, 0)
                if int(item) == expected:
                    self.carrying = (target, expected)

    def handle_placement(self, _, x, y, z, item, accepted):
        point = (int(x), int(y), int(z))
        with self.lock:
            if accepted == '1':
                self.cache_edit(point, int(item))
            if self.placing == (point, int(item)):
                self.placing = None
                if accepted == '1':
                    self.carrying = None

    def cache_edit(self, point, block):
        chunk = self.world.cache.get((chunked(point[0]), chunked(point[2])))
        if chunk is not None:
            chunk[point] = block

    def handle_terrain(self, _, radius):
        with self.lock:
            self.world.legacy_radius = int(radius)
            self.world.cache.clear()
            self.loaded_chunks.clear()

    def handle_night(self, _, night):
        with self.lock:
            self.night = night == '1'
            if not self.night:
                self.zombies.clear()

    def handle_mob(self, _, key, x, y, z, heading, name, pacified, species='0', health='3'):
        with self.lock:
            if self.night and species == '0' and pacified == '0' and int(health) > 0:
                self.zombies[key] = (float(x), float(y) + 1.05, float(z))
            else:
                self.zombies.pop(key, None)

    def handle_mob_removed(self, _, key):
        with self.lock:
            self.zombies.pop(key, None)

    def handle_chat(self, *args):
        sender = self.players.get(int(args[1]))
        return self.on_talk, (f"{sender.nick if sender else args[1]}> {','.join(args[2:])}",)

    def handle_position(self, *args):
        id = int(args[1])
        x,y,z,rx,ry = map(float, args[2:])
        with self.lock:
            player = self.players.get(id, Player(id=id))
            player.position = (x,y,z,rx,ry)
            self.players[id] = player
        return self.on_position, (player,)

    def handle_nick(self, *args):
        id = int(args[1])
        nick = str(args[2])
        with self.lock:
            player = self.players.get(id, Player(id=id))
            player.nick = nick
            self.players[id] = player
        return self.on_nick, (player,)

    def handle_you(self, *args):
        id = int(args[1])
        position = tuple(map(float, args[2:]))
        with self.lock:
            if self.id is None:
                print(f'Joined {self.host}:{self.port} as player {id}', flush=True)
            self.id = id
            player = self.players.get(id, Player(id=id))            
            player.position = position
            self.players[id] = player
            self.spawn_revision += 1
            self.spawn = None
            self.sites = self.digging = self.collecting = self.placing = self.carrying = None
        return self.finish_spawn, (id, position, self.spawn_revision)

    def finish_spawn(self, id, position, revision):
        x, y, z, rx, ry = position
        if y == 0:
            cx, cz = round(x), round(z)
            chunk = self.synced_chunk(chunked(cx), chunked(cz))
            with self.lock:
                y = max((by for (bx, by, bz), block in chunk.items()
                         if bx == cx and bz == cz and self.world.dll.is_obstacle(block)),
                        default=-28) + 2
        with self.lock:
            if revision != self.spawn_revision or self.closed:
                return
            self.move_player(x, y, z, rx, ry)
            self.spawn = (x, y, z)
        self.on_you(id, self.player.position)

    def walk_step(self, goal, radius=0, require_sight=False):
        """Take the first supported step on a bounded route around plaza obstacles."""
        spawn = self.spawn
        start = tuple(map(round, self.player.position[:3]))
        queue = [(0, start, None)]
        seen = {start}
        while queue and len(seen) < 512:
            _, (x, y, z), first = heappop(queue)
            if dist((x, y, z), goal) <= radius and (
                    not require_sight or self.visible((x, y, z), goal)):
                if first:
                    with self.lock:
                        if self.spawn is spawn and not self.closed:
                            self.move_player(*first, atan2(first[0] - start[0], start[2] - first[2]), 0)
                return True
            for nx, nz in ((x+1, z), (x-1, z), (x, z+1), (x, z-1)):
                if (nx, y, nz) in seen:
                    continue
                chunk = self.synced_chunk(chunked(nx), chunked(nz))
                solid = self.world.dll.is_obstacle
                for ny in (y, y + 1, y - 1):
                    pos = (nx, ny, nz)
                    if not solid(chunk.get((nx, ny - 2, nz), 0)):
                        continue
                    if any(solid(block) or block in (12, 13) for block in
                           (chunk.get((nx, h, nz), 0) for h in (ny - 1, ny))):
                        continue
                    if pos not in seen:
                        seen.add(pos)
                        heappush(queue, (dist(pos, goal), pos, first or pos))
                    break
        return False

    def face(self, point):
        dx, dy, dz = (a - b for a, b in zip(point, self.player.position))
        self.move_player(rx=atan2(dx, -dz), ry=atan2(dy, hypot(dx, dz)))

    def visible(self, here, target):
        # Only consult loaded cells; the server decides hits across unseen chunks.
        for step in range(1, 17):
            x, y, z = (round(a + (b - a) * step / 16) for a, b in zip(here, target))
            chunk = self.world.cache.get((chunked(x), chunked(z)))
            if chunk and chunk.get((x, y, z), 0) > 0:
                return False
        return True

    def combat_step(self):
        with self.lock:
            if not self.night or not self.zombies or self.spawn is None:
                return False
            here = self.player.position[:3]
            key, target = min(self.zombies.items(), key=lambda mob: dist(here, mob[1]))
            if dist(here, target) <= 4 and self.visible(here, target):
                self.face(target)
                self.send(f'ZA,{key}')
                return True
            if not self.guard or dist(self.spawn, target) > 16:
                return False
        return self.walk_step(target, 3.5, require_sight=True)

    def work_step(self):
        spawn = self.spawn
        if spawn is None or spawn[1] != FLOOR + 2 or max(abs(spawn[0]), abs(spawn[2])) > 4:
            return False
        with self.lock:
            if self.collecting or self.placing:
                return True
            if self.sites is None:
                offset = self.id % len(SITES)
                self.sites = [worksite(*site) for site in SITES[offset:] + SITES[:offset]]
            sites = self.sites
        for station, markers, jobs in sites:
            if not all(self.get_block(*p) == w for p, w in markers.items()):
                continue
            job = next(((src, dst, w) for src, dst, w in jobs
                        if not self.get_block(*dst) and
                        (self.carrying == (dst, w) or
                         (not self.carrying and self.get_block(*src) == w))), None)
            if job is None:
                continue
            if self.player.position[:3] != station:
                if self.walk_step(station):
                    return True
                continue
            source, target, block = job
            with self.lock:
                if self.spawn is not spawn or self.closed:
                    return True
                if self.carrying:
                    self.face(target)
                    self.placing = (target, block)
                    self.send('B,%d,%d,%d,%d' % (*target, block))
                elif not self.digging or self.digging[0] != source:
                    self.face(source)
                    self.send('MB,%d,%d,%d' % source)
                    self.digging = (source, monotonic() + self.world.dll.is_hardness(block))
                elif monotonic() >= self.digging[1]:
                    self.collecting = job
                    self.digging = None
                    self.remove_block(*source)
            return True
        self.digging = None
        if self.carrying and self.get_block(*self.carrying[0]):
            self.carrying = None
        if dist(self.player.position[:3], spawn) > 4:
            return self.walk_step(spawn, 4)
        return False

    def patrol_step(self):
        spawn = self.spawn
        if spawn is None:
            return
        if self.combat_step():
            return
        if self.guard:
            if self.player.position[:3] != spawn:
                self.walk_step(spawn)
            return
        if self.work_step():
            return
        x, y, z = map(round, self.player.position[:3])
        if max(abs(x - spawn[0]), abs(z - spawn[2])) > 4:
            return  # A command moved this worker away from its spawn patrol.
        directions = [(1, 0), (-1, 0), (0, 1), (0, -1)]
        self.walk_random.shuffle(directions)
        for dx, dz in directions:
            nx, nz = x + dx, z + dz
            if max(abs(nx - spawn[0]), abs(nz - spawn[2])) > 4:
                continue
            chunk = self.synced_chunk(chunked(nx), chunked(nz))
            solid = self.world.dll.is_obstacle
            for ny in (y, y + 1, y - 1):
                feet = chunk.get((nx, ny - 1, nz), 0)
                head = chunk.get((nx, ny, nz), 0)
                if (solid(chunk.get((nx, ny - 2, nz), 0)) and
                        not solid(feet) and not solid(head) and 13 not in (feet, head)):
                    with self.lock:
                        if self.spawn is spawn and not self.closed:
                            self.move_player(nx, ny, nz, atan2(dx, -dz), 0)
                    return

    def handle_block(self, *args):
        p,q,x,y,z,block = map(int, args[1:])
        with self.lock:
            if (p,q) not in self.world.cache:
                self.loaded_chunks.discard((p,q))
            self.world.get_chunk(p,q)[x,y,z] = block
        if type(self).on_block is not CraftBot.on_block:
            return self.on_block, (x,y,z,block)

    def handle_sign(self, *args):
        p,q,x,y,z,face = map(int, args[1:7])
        if (p, q) in self.loading_chunks:
            return  # Loading a route must not replay old sign commands.
        text = ','.join(args[7:])
        return self.on_sign, (x,y,z,face,text)

    def handle_key(self, *args):
        p,q,key = map(int, args[1:])
        return self.on_key, (p,q,key)

    def handle_chunk(self, *args):
        p,q = map(int, args[1:])
        with self.chunk_received:
            self.loading_chunks.discard((p,q))
            self.loaded_chunks.add((p,q))
            self.chunk_received.notify_all()
        return self.on_chunk, (p,q)

    def handle_disconnect(self, *args):
        id = int(args[1])
        self.players.pop(id, None)
        return self.on_disconnect, (id,)

    def handle_redraw(self, *args):
        p,q = map(int, args[1:])
        return self.on_redraw, (p,q)

    def on_talk(self, text):
        pass
    def on_position(self, p):
        pass
    def on_nick(self, player):
        pass
    def on_you(self, id, position):
        pass
    def on_disconnect(self, id):
        pass
    def on_block(self, x,y,z,type):
        pass
    def on_sign(self, x,y,z,face,text):
        pass
    def on_key(self, p,q,key):
        pass
    def on_unhandled(self):
        pass
    def on_chunk(self, p, q):
        pass
    def on_redraw(self, p, q):
        pass

    @thread
    def handler_loop(self):
        next_step = monotonic() + 1
        while not self.closed:
            try:
                if monotonic() >= next_step:
                    next_step = monotonic() + 0.35
                    self.patrol_step()
                timeout = max(0, next_step - monotonic())
                event = self.handler_queue.get(timeout=timeout)
                if event is None:
                    return
                handler, args = event
                handler(*args)
            except Empty:
                continue
            except Exception as e:
                print("Exception in player handler:", e)

    def run(self):
        with socket.create_connection((self.host, self.port)) as self.socket:
            self.send('V,1')
            self.talk('/nick ' + self.nick)
            self.handler_loop()
            try:
                with self.socket.makefile('r', encoding='utf-8') as reader:
                    for line in reader:
                        self.handle_command(line)
                if not self.ready:
                    raise ConnectionError('Server closed the connection before sending spawn')
            finally:
                with self.chunk_received:
                    self.closed = True
                    self.chunk_received.notify_all()
                self.handler_queue.put(None)


def run_cli(bot_type):
    parser = argparse.ArgumentParser(description=f'Start {bot_type.__name__} on a NetCraft TCP server')
    parser.add_argument('host', nargs='?', default='localhost')
    parser.add_argument('port', nargs='?', type=int, default=4080)
    parser.add_argument('--nick', default=bot_type.__name__)
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error('port must be between 1 and 65535')
    try:
        bot_type(args.host, args.port, args.nick).run()
    except (OSError, ValueError) as e:
        parser.exit(1, f'{bot_type.__name__}: {e}\n')
    except KeyboardInterrupt:
        pass