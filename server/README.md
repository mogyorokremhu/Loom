# Loom cloud server

A [Cloudflare Worker](https://developers.cloudflare.com/workers/) that stores Loom macros. It runs
only on the project owner's Cloudflare account: the mod has the address built in (see
`src/CloudConfig.hpp`) and there is no setting to point it somewhere else.

## Deploying

The worker (`loom-cloud`) and its KV namespace (`loom-cloud`) belong to the owner's account.
`.github/workflows/deploy-server.yml` deploys the worker whenever something under `server/` changes
on `main`. It needs three repository secrets (Settings -> Secrets and variables -> Actions):

| Secret | What |
| --- | --- |
| `LOOM_CLOUDFLARE_API_TOKEN` | An API token made from the **Edit Cloudflare Workers** template |
| `LOOM_CLOUDFLARE_ACCOUNT_ID` | Your account ID (Workers & Pages overview, right-hand side) |
| `LOOM_ADMIN_KEY` | A long random string; it becomes the worker's `ADMIN_KEY` secret |

Until the first two exist, the workflow skips the deploy and says so. After a deploy, the worker's
address (`https://loom-cloud.<your-subdomain>.workers.dev`) is shown in the run log and in the
Cloudflare dashboard; put it in `src/CloudConfig.hpp`.

Manual deploy: `cd server && npx wrangler deploy`, then `npx wrangler secret put ADMIN_KEY`.

## Accounts

* The first time someone uploads, Loom registers them and stores a private **token** in the
  `Cloud token` setting. A token proves who the uploader is.
* Logged-in Geometry Dash players register under their account name. Names are unique and a name
  reserved by the admin cannot be taken by anyone else.
* Players who are not logged in register as **Anonymous** (no name is reserved, many anonymous
  users can exist). Anonymous users can never get the Spotlight.

## Spotlight

Only **whitelisted** users can mark an upload as the **Spotlight** (best) macro of a level. It replaces
the level's previous Spotlight macro. Loom asks whitelisted users to choose Spotlight or Standard on
every upload. For everyone else the choice is ignored. Add or remove people with the admin key:

```bash
curl -X POST https://<your-worker>/admin/whitelist \
  -H "X-Admin-Key: <LOOM_ADMIN_KEY>" -H "content-type: application/json" \
  -d '{"name": "SomePlayer", "whitelisted": true}'
```

The response contains that user's token. Send it to them privately; they paste it into the Loom
setting `Cloud token`. Use `"whitelisted": false` to remove someone.

## What the server trusts

The server reads the **level ID, macro name, level name, length and TPS from the macro file itself**,
not from the request, so a macro always ends up on the level it was recorded in. The author shown in
the list is the uploader's registered account, not the name written in the file.

## API

| Method | Path | Notes |
| --- | --- | --- |
| `POST` | `/register` | `{name}` or `{anonymous: true}`, returns `{name, token}` |
| `GET` | `/me` | needs `Authorization: Bearer <token>`, returns `{name, whitelisted, anonymous}` |
| `GET` | `/macros?level=<id>` | Spotlight first, then most downloaded |
| `POST` | `/macros` | `{data: <base64 .loom>, spotlight?: bool}`, needs a token |
| `GET` | `/macros/<id>/download` | raw `.loom` file |
| `DELETE` | `/macros/<id>` | the owner (not anonymous) or the admin |
| `POST` | `/admin/whitelist` | needs `X-Admin-Key` |

## Limits

* Macros are capped at about 1 MB. There is no per-user rate limit yet.
* KV is eventually consistent, so a fresh upload can take a few seconds to show up in the list.
