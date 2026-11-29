# Loom cloud server

A small [Cloudflare Worker](https://developers.cloudflare.com/workers/) that stores
Loom macros. The mod talks to it over HTTPS; the URL is set in Loom's settings
(`Cloud server URL`).

## Deploy

```bash
cd server
npx wrangler kv namespace create LOOM      # copy the id into wrangler.toml
npx wrangler secret put ADMIN_KEY          # any long random string, keep it private
npx wrangler deploy
```

Wrangler prints the worker URL (`https://loom-cloud.<you>.workers.dev`). Put that URL in the
Loom setting `Cloud server URL`.

## How accounts work

* The first time someone uploads, Loom registers their Geometry Dash player name and stores a
  private **token** in the `Cloud token` setting. The token is what proves who they are.
* Names are unique. A name can't be registered twice, and a name that has been reserved by the
  admin can't be taken by anyone else.

## Featured macros

A **whitelisted** user's upload is marked featured automatically and replaces the previous
featured macro of that level. Everyone else's uploads are normal. Add or remove people with the
admin key:

```bash
curl -X POST https://<your-worker>/admin/whitelist \
  -H "X-Admin-Key: <ADMIN_KEY>" -H "content-type: application/json" \
  -d '{"name": "SomePlayer", "whitelisted": true}'
```

The response contains that user's token. Send it to them privately; they paste it into the Loom
setting `Cloud token`. Use `"whitelisted": false` to remove someone.

## API

| Method | Path | Notes |
| --- | --- | --- |
| `POST` | `/register` | `{name}` returns `{name, token}` |
| `GET` | `/macros?level=<id>` | featured first, then most downloaded |
| `POST` | `/macros` | needs `Authorization: Bearer <token>` |
| `GET` | `/macros/<id>/download` | raw `.loom` file |
| `DELETE` | `/macros/<id>` | the owner or the admin |
| `POST` | `/admin/whitelist` | needs `X-Admin-Key` |

## Limits and notes

* Macros are capped at about 1 MB. There is no per-user rate limit yet.
* Uploads are checked for the `LOOM` file header, but their contents are not validated further.
* KV is eventually consistent, so a fresh upload can take a few seconds to show in the list.
