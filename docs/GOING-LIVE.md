# Putting Axiom on the internet

Right now Axiom runs inside your Codespace, so only you can open it. This guide puts it on a real web
address (like `axiom.yourname.com`) that anyone can visit, with HTTPS, working email, and backups.

It takes about an hour the first time. You'll need a credit card for the server (from about $5–6/month).

---

## 1. Get a domain name

Buy a domain from any registrar, such as Cloudflare, Namecheap or Porkbun. A `.com` usually costs about $10/year.
You can use the whole domain (`yourname.com`) or a subdomain (`axiom.yourname.com`).

## 2. Rent a small server

Any provider that gives you an Ubuntu server works. Some common choices are DigitalOcean, Hetzner, Linode and Vultr.

- **Image:** Ubuntu 24.04
- **Size:** 2 GB of memory is enough to start. Video processing is the heavy part, so pick 4 GB if you expect many uploads.
- **Disk:** videos take space. Plan roughly 10 MB per uploaded minute.
- Add your SSH key when the provider asks. Their sign-up page explains how.

Write down the server's **IP address**.

## 3. Point the domain at the server

At your registrar, add a DNS record:

| Type | Name | Value |
|---|---|---|
| `A` | `axiom` (or `@` for the whole domain) | your server's IP address |

DNS can take a few minutes to an hour to update.

## 4. Install Docker and Axiom on the server

Connect to the server (`ssh root@YOUR_IP`), then run:

```bash
curl -fsSL https://get.docker.com | sh
git clone https://github.com/GGGMARIGOLD/Axiom2.git axiom
cd axiom
```

## 5. Set up email (optional, but needed for password resets)

Without this step, Axiom works fine, but emails, such as password resets and email confirmations, only appear in the server log.

1. Sign up for an email-sending service. Resend, Mailgun, Postmark and Brevo all have free tiers.
2. In that service, add and verify your domain. They give you DNS records to copy into your registrar.
3. Find the service's **SMTP** settings: a host, a port, a username and a password (often called an API key).

## 6. Create the settings file

In the `axiom` folder on the server, create a file called `.env`:

```bash
nano .env
```

Paste this in and fill in your own values:

```ini
AXIOM_DOMAIN=axiom.yourname.com

# Email: remove these four lines if you skipped step 5
AXIOM_SMTP_URL=smtps://smtp.resend.com:465
AXIOM_SMTP_USER=resend
AXIOM_SMTP_PASS=re_your_api_key_here
AXIOM_MAIL_FROM=Axiom <no-reply@yourname.com>
```

Save with Ctrl + O, Enter, then exit with Ctrl + X. **Never commit `.env` to GitHub.** It's already in `.gitignore`.

## 7. Start it

```bash
docker compose up -d --build
docker compose logs axiom
```

The first build takes a few minutes. Caddy gets a free HTTPS certificate automatically.

The log shows a **setup code** for the owner account. Open `https://axiom.yourname.com`, sign up with the username `marigold`, and enter that code when the form asks for it. That account is permanently the site owner.

## 8. Back up your data

All accounts, videos and settings are stored in one Docker volume. To make a backup file:

```bash
docker run --rm -v axiom_axiom-data:/data -v "$PWD":/backup ubuntu tar czf /backup/axiom-backup-$(date +%F).tgz -C /data .
```

Copy that file somewhere else regularly, such as your computer or cloud storage. Many server providers also offer automatic snapshots for a small fee, so turn that on too.

## 9. Updating later

When there are new changes on GitHub:

```bash
cd axiom
git pull
docker compose up -d --build
```

Your data is kept across updates. The database upgrades itself.

---

## Checklist before you invite people

- [ ] Site opens at `https://` with a padlock
- [ ] You signed up as `marigold` and see **Admin** in the sidebar
- [ ] Email works: Settings → Sign-in & security → *Send confirmation email*, and it arrives
- [ ] Two-factor sign-in is on for your owner account
- [ ] You made and downloaded a backup
- [ ] You read the "Before you go live" list in [SECURITY.md](../SECURITY.md)
