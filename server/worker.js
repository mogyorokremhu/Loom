// Loom cloud server: a Cloudflare Worker backed by one KV namespace (binding: LOOM).
//
// Keys
//   u:<name lowercase>   user record   {name, token, whitelisted}
//   t:<token>            token index   -> name lowercase
//   m:<id>               macro record  {meta..., data(base64)}
//   l:<levelId>:<id>     level index   (metadata = macro meta, used for listing)
//   f:<levelId>          id of the featured macro for that level
//
// Featured macros: when a *whitelisted* user uploads a macro it becomes the
// featured macro of its level automatically (replacing the previous one).
// Whitelisting is done by the admin with the ADMIN_KEY secret (see README).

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

async function auth(request, env) {
  const h = request.headers.get("authorization") || "";
  const token = h.startsWith("Bearer ") ? h.slice(7).trim() : "";
  if (!token) return null;
  const key = await env.LOOM.get(`t:${token}`);
  if (!key) return null;
  const user = await env.LOOM.get(`u:${key}`, "json");
  return user && user.token === token ? user : null;
}

const isAdmin = (request, env) => env.ADMIN_KEY && request.headers.get("x-admin-key") === env.ADMIN_KEY;

async function setIndex(env, meta) {
  await env.LOOM.put(`l:${meta.levelId}:${meta.id}`, "", { metadata: meta });
}

async function register(request, env) {
  const body = await request.json().catch(() => ({}));
  const name = String(body.name || "").trim();
  if (!NAME_RE.test(name)) return fail(400, "Name must be 3-20 letters, digits, spaces, - or _");
  const lower = name.toLowerCase();
  if (await env.LOOM.get(`u:${lower}`)) return fail(409, "That name is taken or reserved");
  const token = newToken();
  await env.LOOM.put(`u:${lower}`, JSON.stringify({ name, token, whitelisted: false }));
  await env.LOOM.put(`t:${token}`, lower);
  return json({ name, token });
}

async function adminWhitelist(request, env) {
  if (!isAdmin(request, env)) return fail(403, "Forbidden");
  const body = await request.json().catch(() => ({}));
  const name = String(body.name || "").trim();
  if (!NAME_RE.test(name)) return fail(400, "Invalid name");
  const lower = name.toLowerCase();
  const whitelisted = body.whitelisted !== false;
  let user = await env.LOOM.get(`u:${lower}`, "json");
  if (!user) {
    user = { name, token: newToken(), whitelisted };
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

  const levelId = Number.parseInt(body.levelId, 10);
  const name = String(body.name || "").trim().slice(0, 60);
  if (!(levelId > 0) || !name) return fail(400, "Missing level ID or name");
  const data = String(body.data || "");
  if (!data || data.length > MAX_DATA) return fail(413, "Macro is empty or too large");
  let bytes;
  try { bytes = b64ToBytes(data); } catch { return fail(400, "Invalid data"); }
  if (String.fromCharCode(...bytes.slice(0, 4)) !== "LOOM") return fail(400, "Not a Loom macro");

  const meta = {
    id: randomId(10),
    name,
    author: user.name,
    levelId,
    levelName: String(body.levelName || "").slice(0, 40),
    frames: Math.max(0, Number.parseInt(body.frames, 10) || 0),
    tps: Number(body.tps) || 240,
    featured: false,
    downloads: 0,
    created: Date.now(),
  };

  if (user.whitelisted) {
    meta.featured = true;
    const prevId = await env.LOOM.get(`f:${levelId}`);
    if (prevId) {
      const prev = await env.LOOM.get(`m:${prevId}`, "json");
      if (prev) {
        prev.featured = false;
        await env.LOOM.put(`m:${prevId}`, JSON.stringify(prev));
        const { data: _d, ...prevMeta } = prev;
        await setIndex(env, prevMeta);
      }
    }
    await env.LOOM.put(`f:${levelId}`, meta.id);
  }

  await env.LOOM.put(`m:${meta.id}`, JSON.stringify({ ...meta, data }));
  await setIndex(env, meta);
  return json({ id: meta.id, featured: meta.featured });
}

async function list(url, env) {
  const level = Number.parseInt(url.searchParams.get("level"), 10);
  if (!(level > 0)) return fail(400, "Missing level");
  const res = await env.LOOM.list({ prefix: `l:${level}:`, limit: 200 });
  const macros = res.keys.map((k) => k.metadata).filter(Boolean);
  macros.sort((a, b) => Number(b.featured) - Number(a.featured) || b.downloads - a.downloads || b.created - a.created);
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
  if (!isAdmin(request, env) && (!user || user.name !== rec.author)) return fail(403, "Not your macro");
  await env.LOOM.delete(`m:${id}`);
  await env.LOOM.delete(`l:${rec.levelId}:${id}`);
  if ((await env.LOOM.get(`f:${rec.levelId}`)) === id) await env.LOOM.delete(`f:${rec.levelId}`);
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
