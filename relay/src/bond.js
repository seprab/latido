// The shared "rocket" between Montréal and Bogotá.
//
// The rocket only moves on his messages: every voice note, text or heart he sends
// pushes it forward by its points (capped per day). Papá's messages and listens
// don't count (the relay decides, see RelayCore.deliverMsg). Time alone,
// silence, visits and pauses never move it. Landing in the other city unlocks a
// coupon, at most one per week (Monday-Sunday, Bogotá time); a rocket that lands
// when this week's coupon is already taken waits on the pad until Monday.
// fuel (0..100) is only the "how much you've talked lately" meter on screen: it
// rises with the same points and fades over time, but doesn't drive the rocket.
// The rocket never goes backwards and unlocked coupons are never lost.
// Pure functions only: the relay, the tests and the simulator all use this file.

export const BOND = {
  FLOOR: 0,
  START: 50,
  MAX: 100,
  DECAY_PER_H: 9 / 24,    // the fuel meter fades ~9 per day
  TRIP: 100,              // points for one trip: ~5 days of talking at the daily cap
  DAILY_CAP: 20,          // most points that count in one day
  HEART_DAILY_CAP: 2,     // one heart a day counts: hearts alone can't carry the rocket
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

// Brings the bond up to `nowMs`: fades the fuel meter and unlocks a coupon if the
// rocket has landed (or is waiting on the pad and a new week started). Returns
// { bond, unlocked } with unlocked 0 or 1. Mutates nothing: returns a new object.
export function advance(prev, nowMs) {
  const b = { ...prev };
  let unlocked = 0;
  if (!b.enabled) return { bond: b, unlocked };
  const hours = Math.max(0, nowMs - b.at) / HOUR;
  if (b.mode === "normal") b.fuel = Math.max(BOND.FLOOR, b.fuel - BOND.DECAY_PER_H * hours);
  b.at = Math.max(b.at, nowMs);
  if (b.mode !== "paused" && (b.waiting || b.pos >= BOND.TRIP)) {
    const wk = weekKey(nowMs);
    if (b.lastGiftWeek === wk) {
      b.waiting = true;
      b.pos = BOND.TRIP;
    } else {
      b.lastGiftWeek = wk;
      b.waiting = false;
      b.pos = 0;
      b.trips += 1;
      b.gifts += 1;
      unlocked = 1;
    }
  }
  return { bond: b, unlocked };
}

// Counts one interaction, respecting the daily caps: the same points fill the fuel
// meter and push the rocket (not during visits or pauses, and not past the landing).
// Call advance() before (to fade) and after (to unlock if it landed).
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
  const add = Math.max(0, Math.min(want, BOND.DAILY_CAP - b.dayAdded));
  b.dayAdded += add;
  b.fuel = Math.min(BOND.MAX, b.fuel + add);
  if (b.mode === "normal" && !b.waiting) b.pos = Math.min(BOND.TRIP, b.pos + add);
  b.lastInteraction = nowMs;
  return b;
}

// Points still needed for the next coupon, for the phone app (null when paused or off).
export function pointsToGo(b) {
  if (!b.enabled || b.mode === "paused") return null;
  return b.waiting ? 0 : Math.max(0, Math.ceil(BOND.TRIP - b.pos));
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
