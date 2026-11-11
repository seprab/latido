// The shared "rocket" between Montréal and Bogotá.
//
// fuel (6..100) is the connection level: messages from either side add fuel
// (capped per day), and it fades a little every hour, never below FLOOR.
// Each hour the rocket advances by an amount that depends on fuel. Landing in the
// other city unlocks a coupon, at most one per week (Monday-Sunday, Bogotá time).
// The rocket never goes backwards and unlocked coupons are never lost.
// Pure functions only: the relay, the tests and the simulator all use this file.

export const BOND = {
  FLOOR: 6,
  START: 50,
  MAX: 100,
  GRACE_H: 0,             // fuel fades continuously; messages refill it
  DECAY_PER_H: 9 / 24,    // ~9 fuel per day
  TRIP: 100,              // distance of one trip
  FULL_SPEED_DAYS: 5,     // at fuel 100 a trip takes 5 days
  SPEED_CURVE: 1.0,       // speed proportional to fuel
  DAILY_CAP: 20,          // most fuel that can be added in one day
  HEART_DAILY_CAP: 4,     // hearts alone can't carry the rocket
  POINTS: { voice: 10, listen: 5, heart: 2, text: 4 },
  TZ_OFFSET_MIN: -300,    // Bogotá
};

const HOUR = 3600_000;

export function newBond(nowMs) {
  return {
    fuel: BOND.START, pos: 0, trips: 0, waiting: false, mode: "normal", enabled: true, gifts: 0,
    at: nowMs, lastInteraction: nowMs, day: dayKey(nowMs), dayAdded: 0, lastGiftWeek: null,
  };
}

function local(ms) {
  return new Date(ms + BOND.TZ_OFFSET_MIN * 60_000);
}

export function dayKey(ms) {
  return local(ms).toISOString().slice(0, 10);
}

// The Monday (YYYY-MM-DD) of the Bogotá week containing `ms`.
export function weekKey(ms) {
  const d = local(ms);
  const back = (d.getUTCDay() + 6) % 7;  // Monday = 0
  return new Date(d.getTime() - back * 86400_000).toISOString().slice(0, 10);
}

export function speedPerHour(fuel) {
  return (BOND.TRIP / (BOND.FULL_SPEED_DAYS * 24)) * Math.pow(fuel / 100, BOND.SPEED_CURVE);
}

// Advances the bond to `nowMs`. Returns { bond, unlocked } where `unlocked` is how
// many trips completed (0 or 1 per week). Mutates nothing: returns a new object.
export function advance(prev, nowMs) {
  const b = { ...prev };
  let unlocked = 0;
  if (!b.enabled || nowMs <= b.at) return { bond: b, unlocked };

  // A rocket waiting on the pad takes off as soon as a new week starts.
  const tryUnlock = (t) => {
    const wk = weekKey(t);
    if (b.lastGiftWeek === wk) { b.waiting = true; b.pos = BOND.TRIP; return; }
    b.lastGiftWeek = wk;
    b.waiting = false;
    b.pos = 0;
    b.trips += 1;
    b.gifts += 1;
    unlocked += 1;
  };

  let t = b.at;
  while (t < nowMs) {
    const step = Math.min(HOUR, nowMs - t);
    const h = step / HOUR;
    t += step;
    if (b.mode === "paused") continue;
    // fade (not during visits: you're together)
    if (b.mode !== "visit" && t - b.lastInteraction > BOND.GRACE_H * HOUR) {
      b.fuel = Math.max(BOND.FLOOR, b.fuel - BOND.DECAY_PER_H * h);
    }
    if (b.waiting) {
      tryUnlock(t);
      continue;
    }
    b.pos += speedPerHour(b.fuel) * h;
    if (b.pos >= BOND.TRIP) tryUnlock(t);
  }
  b.at = nowMs;
  return { bond: b, unlocked };
}

// Adds fuel for one interaction, respecting the daily cap. Call after advance().
export function interact(prev, kind, nowMs) {
  const b = { ...prev };
  if (!b.enabled) return b;
  const day = dayKey(nowMs);
  if (b.day !== day) { b.day = day; b.dayAdded = 0; b.dayHearts = 0; }
  let want = BOND.POINTS[kind] || 0;
  if (kind === "heart") {
    want = Math.max(0, Math.min(want, BOND.HEART_DAILY_CAP - (b.dayHearts || 0)));
    b.dayHearts = (b.dayHearts || 0) + want;
  }
  const add = Math.max(0, Math.min(want, BOND.DAILY_CAP - b.dayAdded, BOND.MAX - b.fuel));
  b.fuel += add;
  b.dayAdded += add;
  b.lastInteraction = nowMs;
  return b;
}

// Rough estimate (hours) until the next gift, for the phone app.
export function etaHours(b, nowMs) {
  if (!b.enabled || b.mode === "paused") return null;
  const thisWeek = b.lastGiftWeek === weekKey(nowMs);
  const remaining = b.waiting ? 0 : BOND.TRIP - b.pos;
  let h = remaining / speedPerHour(Math.max(b.fuel, BOND.FLOOR));
  if (thisWeek || b.waiting) {
    // Can't open before next Monday 00:00 Bogotá.
    const d = local(nowMs);
    const toMonday = ((8 - d.getUTCDay()) % 7 || 7) * 24 - d.getUTCHours() - d.getUTCMinutes() / 60;
    h = Math.max(h, toMonday);
  }
  return Math.round(h);
}

// Flat snapshot for the devices.
export function bondFrame(b) {
  return {
    v: 1, t: "bond", fuel: Math.round(b.fuel), pos: Math.min(1000, Math.round((b.pos / BOND.TRIP) * 1000)),
    trips: b.trips, waiting: !!b.waiting, mode: b.mode, gifts: b.gifts,
  };
}

// ---------------------------------------------------------------- coupons

export const TIERS = { common: 70, special: 25, rare: 5 };
export const TAGS = ["papa", "abuela"];

// Picks the next coupon: weighted by tier, no repeats until the enabled pool is used up.
export function drawCoupon(pool, rand = Math.random) {
  let candidates = pool.filter((c) => c.enabled && !c.drawn);
  if (!candidates.length) {
    for (const c of pool) c.drawn = false;  // new cycle
    candidates = pool.filter((c) => c.enabled);
  }
  if (!candidates.length) return null;
  const present = Object.keys(TIERS).filter((t) => candidates.some((c) => c.tier === t));
  const total = present.reduce((s, t) => s + TIERS[t], 0);
  let r = rand() * total, tier = present[present.length - 1];
  for (const t of present) { if ((r -= TIERS[t]) < 0) { tier = t; break; } }
  const inTier = candidates.filter((c) => c.tier === tier);
  return inTier[Math.floor(rand() * inTier.length)];
}

// The starter pool. Mostly quality time; Papá edits it in the phone app.
const P = (title, tier = "common") => ({ title, tag: "papa", tier });
const G = (title, tier = "common") => ({ title, tag: "abuela", tier });
export const DEFAULT_POOL = [
  // With Papá, often by video call
  P("Una llamada para contarte un cuento"), P("Jugar un videojuego juntos en línea"), P("Una videollamada de chistes"),
  P("Dibujar lo mismo al mismo tiempo"), P("Cocinar la misma receta por videollamada", "special"),
  P("Escoger la canción que cantamos juntos"), P("Una adivinanza súper difícil de Papá"), P("Ver juntos un video que tú escojas"),
  P("Papá te cuenta cómo era cuando tenía tu edad"), P("Inventar un cuento juntos"), P("Papá te canta tu canción favorita"),
  P("Una partida de ajedrez o damas en línea"), P("Construir algo juntos en un juego"), P("Una tarde de preguntas: tú preguntas, Papá responde"),
  P("Papá te enseña un truco de magia"), P("Un tour por videollamada de la casa de Papá"), P("Un concurso de caras chistosas"),
  P("Leer juntos un capítulo de un libro"), P("Papá te manda una foto de algo de Montréal que tú escojas"),
  P("Diseñar juntos un personaje para Chispa", "special"), P("Una sesión de Lego o bloques por videollamada"),
  P("Papá te enseña una palabra en inglés cada día por una semana"), P("Planear juntos el próximo plan de visita"),
  P("Escoger el fondo de pantalla de tu Latido", "special"), P("Una carrera de adivinar dibujos"),
  // With Papá, on his visits
  P("Un abrazo gigante"), P("Un abrazo de oso de 10 segundos"), P("Desayuno de panqueques con Papá", "special"),
  P("Ir al cine juntos", "special"), P("Un día de parque con Papá", "special"), P("Construir un fuerte de cobijas"),
  P("Noche de película con crispetas", "special"), P("Ir a comer helado juntos"), P("Un paseo en bicicleta juntos", "special"),
  P("Una tarde de juegos de mesa"), P("Ir a la piscina juntos", "special"), P("Visitar un museo de ciencias", "special"),
  P("Hacer un experimento de ciencia juntos", "special"), P("Imprimir en 3D algo que tú diseñes", "special"),
  P("Tú escoges el plan de todo un día", "rare"), P("Ir a ver un partido de fútbol", "rare"),
  P("Un juguete que tú escojas", "rare"), P("Un videojuego nuevo", "rare"), P("Un día en un parque de diversiones", "rare"),
  P("Armar juntos un kit de robótica", "rare"), P("Ir a un show o concierto juntos", "rare"),
  P("Volar una cometa juntos", "special"), P("Una guerra de cosquillas"), P("Una pijamada en la sala", "special"),
  P("Cocinar juntos tu comida favorita", "special"), P("Una caminata a la montaña", "special"),
  P("Comida china con Papá", "special"), P("Una pizza que tú armes", "special"), P("Jugar fútbol en el parque"),
  // With la abuela, in Bogotá
  G("Hacer galletas con la abuela"), G("Un helado con la abuela"), G("Una tarde de juegos de mesa con la abuela"),
  G("Escoger el postre del domingo"), G("Ir al parque con la abuela"), G("La abuela te cuenta historias de Papá de niño"),
  G("Un chocolate caliente con la abuela"), G("Ver una película en casa con la abuela"), G("Hacer un álbum de fotos con la abuela"),
  G("Sembrar una planta con la abuela"), G("Un desayuno especial donde la abuela"), G("Escoger la música del almuerzo"),
  G("Comida china con la abuela", "special"), G("Ir al cine con la abuela", "special"), G("Pizza para la cena", "special"),
  G("Ir a un museo con la abuela", "special"), G("Subir a Monserrate con la abuela", "special"),
  G("Una salida a comer lo que tú escojas", "special"), G("Ir a la biblioteca y sacar un libro", "special"),
  G("Un libro o cómic que tú escojas", "rare"), G("Un juguete pequeño", "rare"), G("Una salida al zoológico", "rare"),
].map((c, i) => ({ id: `p${i + 1}`, ...c, enabled: true, drawn: false }));
