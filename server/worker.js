// Loom cloud server: a Cloudflare Worker backed by one KV namespace (binding: LOOM).
//
// Keys
//   t:<token>            token index   -> user key
//   u:<user key>         user record   {name, token, whitelisted, anonymous}
//                        (user key = lowercase name, or "anon:<id>" for anonymous users)
//   m:<id>               macro record  {meta..., data(base64)}
//   l:<levelId>:<id>     level index   (metadata = macro meta, used for listing)
//   s:<levelId>          id of the Spotlight macro for that level
//
// Everything about a macro that matters (level ID, name, level name, length, TPS) is read from
// the macro file itself, not from what the client claims.
//
// Spotlight: only whitelisted users can mark a macro as the Spotlight (best) macro of a level.
// It replaces the previous Spotlight macro of that level. Whitelisting is done by the admin with
// the ADMIN_KEY secret (see README).

const MAX_DATA = 1_500_000; // base64 characters
const NAME_RE = /^[A-Za-z0-9_ -]{3,20}$/;

const cors = {
  "access-control-allow-origin": "*",
  "access-control-allow-headers": "authorization, content-type, x-admin-key",
  "access-control-allow-methods": "GET, POST, DELETE, OPTIONS",
};
const json = (obj, status = 200) =>
  new Response(JSON.stringify(obj), { status, headers: { "content-type": "application/json", ...cors } });
const fail = (status, error) => json({ error }, status);

const randomId = (n) => [...crypto.getRandomValues(new Uint8Array(n))].map((b) => "abcdefghijklmnopqrstuvwxyz0123456789"[b % 36]).join("");
const newToken = () => crypto.randomUUID().replaceAll("-", "") + randomId(16);

function b64ToBytes(b64) {
  const std = b64.replaceAll("-", "+").replaceAll("_", "/");
  const bin = atob(std);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

// Reads the header of a .loom file (little endian). Returns null if it is not a valid macro.
//   "LOOM" u16 version | f32 tps | u32 levelId | u8 platformer | str name | str author | str levelName
//   u32 actionCount | actions (u32 frame, u8 button, u8 flags) ...
function parseMacro(bytes) {
  try {
    if (String.fromCharCode(...bytes.slice(0, 4)) !== "LOOM") return null;
    const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const dec = new TextDecoder();
    let o = 4;
    const version = v.getUint16(o, true); o += 2;
    if (version !== 1) return null;
    const tps = v.getFloat32(o, true); o += 4;
    const levelId = v.getUint32(o, true); o += 4;
    o += 1; // platformer flag
    const str = () => {
      const n = v.getUint16(o, true); o += 2;
      const s = dec.decode(bytes.subarray(o, o + n)); o += n;
      return s;
    };
    const name = str();
    const author = str();
    const levelName = str();
    const count = v.getUint32(o, true); o += 4;
    if (count === 0 || o + count * 6 > bytes.byteLength) return null;
    const frames = v.getUint32(o + (count - 1) * 6, true);
    return { tps, levelId, name, author, levelName, frames };
  } catch {
    return null;
  }
}

async function auth(request, env) {
  const h = request.headers.get("authorization") || "";
  const token = h.startsWith("Bearer ") ? h.slice(7).trim() : "";
  if (!token) return null;
  const key = await env.LOOM.get(`t:${token}`);
  if (!key) return null;
  const user = await env.LOOM.get(`u:${key}`, "json");
  return user && user.token === token ? user : null;
}

// Both sides are trimmed so a stray space or line break saved with the secret can't lock the admin out.
const isAdmin = (request, env) => {
  const expected = String(env.ADMIN_KEY || "").trim();
  const given = String(request.headers.get("x-admin-key") || "").trim();
  return expected.length > 0 && given === expected;
};

async function setIndex(env, meta) {
  await env.LOOM.put(`l:${meta.levelId}:${meta.id}`, "", { metadata: meta });
}

// Named accounts are unique. Anonymous users get a token but no reserved name.
async function register(request, env) {
  const body = await request.json().catch(() => ({}));
  const token = newToken();

  if (body.anonymous === true) {
    const key = `anon:${randomId(12)}`;
    await env.LOOM.put(`u:${key}`, JSON.stringify({ name: "Anonymous", token, whitelisted: false, anonymous: true }));
    await env.LOOM.put(`t:${token}`, key);
    return json({ name: "Anonymous", token });
  }

  const name = String(body.name || "").trim();
  if (!NAME_RE.test(name)) return fail(400, "Name must be 3-20 letters, digits, spaces, - or _");
  const lower = name.toLowerCase();
  if (lower.startsWith("anonymous")) return fail(409, "That name is reserved");
  if (await env.LOOM.get(`u:${lower}`)) return fail(409, "That name is taken or reserved");
  await env.LOOM.put(`u:${lower}`, JSON.stringify({ name, token, whitelisted: false, anonymous: false }));
  await env.LOOM.put(`t:${token}`, lower);
  return json({ name, token });
}

async function me(request, env) {
  const user = await auth(request, env);
  if (!user) return fail(401, "Not signed in");
  return json({ name: user.name, whitelisted: !!user.whitelisted, anonymous: !!user.anonymous });
}

async function adminWhitelist(request, env) {
  if (!isAdmin(request, env)) return fail(403, "Forbidden");
  const body = await request.json().catch(() => ({}));
  const name = String(body.name || "").trim();
  if (!NAME_RE.test(name) || name.toLowerCase().startsWith("anonymous")) return fail(400, "Invalid name");
  const lower = name.toLowerCase();
  const whitelisted = body.whitelisted !== false;
  let user = await env.LOOM.get(`u:${lower}`, "json");
  if (!user) {
    user = { name, token: newToken(), whitelisted, anonymous: false };
    await env.LOOM.put(`t:${user.token}`, lower);
  } else {
    user.whitelisted = whitelisted;
  }
  await env.LOOM.put(`u:${lower}`, JSON.stringify(user));
  // The token is returned so it can be handed to the whitelisted user.
  return json({ name: user.name, whitelisted: user.whitelisted, token: user.token });
}

async function upload(request, env) {
  const user = await auth(request, env);
  if (!user) return fail(401, "Not signed in");
  const body = await request.json().catch(() => null);
  if (!body) return fail(400, "Invalid JSON");

  const data = String(body.data || "");
  if (!data || data.length > MAX_DATA) return fail(413, "Macro is empty or too large");
  let bytes;
  try { bytes = b64ToBytes(data); } catch { return fail(400, "Invalid data"); }

  const info = parseMacro(bytes);
  if (!info) return fail(400, "Not a valid Loom macro");
  if (!(info.levelId > 0)) return fail(400, "This macro has no level ID");

  const meta = {
    id: randomId(10),
    name: (info.name || "untitled").slice(0, 60),
    author: user.name,
    levelId: info.levelId,
    levelName: info.levelName.slice(0, 40),
    frames: info.frames,
    tps: info.tps > 0 ? info.tps : 240,
    spotlight: false,
    downloads: 0,
    created: Date.now(),
  };

  // Only whitelisted users may pick the Spotlight; for everyone else the flag is ignored.
  if (user.whitelisted && body.spotlight === true) {
    meta.spotlight = true;
    const prevId = await env.LOOM.get(`s:${meta.levelId}`);
    if (prevId) {
      const prev = await env.LOOM.get(`m:${prevId}`, "json");
      if (prev) {
        prev.spotlight = false;
        await env.LOOM.put(`m:${prevId}`, JSON.stringify(prev));
        const { data: _d, ...prevMeta } = prev;
        await setIndex(env, prevMeta);
      }
    }
    await env.LOOM.put(`s:${meta.levelId}`, meta.id);
  }

  await env.LOOM.put(`m:${meta.id}`, JSON.stringify({ ...meta, data }));
  await setIndex(env, meta);
  return json({ id: meta.id, levelId: meta.levelId, spotlight: meta.spotlight });
}

async function list(url, env) {
  const level = Number.parseInt(url.searchParams.get("level"), 10);
  if (!(level > 0)) return fail(400, "Missing level");
  const res = await env.LOOM.list({ prefix: `l:${level}:`, limit: 200 });
  const macros = res.keys.map((k) => k.metadata).filter(Boolean);
  macros.sort((a, b) => Number(b.spotlight) - Number(a.spotlight) || b.downloads - a.downloads || b.created - a.created);
  return json({ macros });
}

async function download(id, env) {
  const rec = await env.LOOM.get(`m:${id}`, "json");
  if (!rec) return fail(404, "Macro not found");
  rec.downloads = (rec.downloads || 0) + 1;
  await env.LOOM.put(`m:${id}`, JSON.stringify(rec));
  const { data, ...meta } = rec;
  await setIndex(env, meta);
  return new Response(b64ToBytes(data), { headers: { "content-type": "application/octet-stream", ...cors } });
}

async function remove(request, id, env) {
  const rec = await env.LOOM.get(`m:${id}`, "json");
  if (!rec) return fail(404, "Macro not found");
  const user = await auth(request, env);
  if (!isAdmin(request, env) && (!user || user.name !== rec.author || user.anonymous)) return fail(403, "Not your macro");
  await env.LOOM.delete(`m:${id}`);
  await env.LOOM.delete(`l:${rec.levelId}:${id}`);
  if ((await env.LOOM.get(`s:${rec.levelId}`)) === id) await env.LOOM.delete(`s:${rec.levelId}`);
  return json({ ok: true });
}

export default {
  async fetch(request, env) {
    if (request.method === "OPTIONS") return new Response(null, { headers: cors });
    const url = new URL(request.url);
    const path = url.pathname.replace(/\/+$/, "") || "/";
    try {
      if (path === "/" && request.method === "GET") return json({ name: "loom-cloud", ok: true });
      if (path === "/register" && request.method === "POST") return await register(request, env);
      if (path === "/me" && request.method === "GET") return await me(request, env);
      if (path === "/admin/whitelist" && request.method === "POST") return await adminWhitelist(request, env);
      if (path === "/macros" && request.method === "POST") return await upload(request, env);
      if (path === "/macros" && request.method === "GET") return await list(url, env);
      const m = path.match(/^\/macros\/([a-z0-9]+)(\/download)?$/);
      if (m && m[2] && request.method === "GET") return await download(m[1], env);
      if (m && !m[2] && request.method === "DELETE") return await remove(request, m[1], env);
      return fail(404, "Not found");
    } catch (e) {
      return fail(500, "Server error");
    }
  },
};
