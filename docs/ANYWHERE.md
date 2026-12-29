# Using ClauDS away from home

The console needs an address it can reach. The link is encrypted and both ends prove who they are, so it's safe to carry over someone else's network. Still, an open port is an open port: keep the bridge up to date, and close the tunnel when you don't need it.

Pair at home first. Then pick one of these and tell the console the address in **Settings > Bridge address**.

## A. Your own computer, through a TCP tunnel

Use any service that forwards **raw TCP** to port 4747, for example `ngrok tcp 4747`, or a port forward on your router. HTTP-only tunnels won't work. Your computer has to stay on and awake.

## B. An always-on server

Works with your computer switched off. You need a small Linux server or a container host that offers a TCP port and a persistent disk. 1 GB of memory is enough without voice, 2 GB with it.

```
# on your computer: make a sign-in token for the server, and a key for the console
claude setup-token
openssl rand -hex 32

# on the server, in the bridge folder
docker build -t clauds .
docker run -d --name clauds --restart unless-stopped -p 4747:4747 -v clauds:/data \
  -e CLAUDE_CODE_OAUTH_TOKEN=<token> -e CLAUDS_KEY=<key> clauds
docker exec clauds git clone <your repo> /data/projects/app
docker exec clauds /opt/py/bin/python /app/clauds_bridge.py add /data/projects/app
```

Then put this in `/3ds/ClauDS/config.txt` on the SD card:

```
key=<the same key>
host=<server address>:4747
```

This key stays the same through updates, unlike one made by pairing. Treat both secrets like passwords. Anyone with the token can use your Claude plan, and anyone with the key can ask Claude to work on that server. This is for your own use: Anthropic doesn't allow running other people's requests through one person's Claude plan.
