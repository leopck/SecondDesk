# Use SecondDesk Away From Home

Connect your phone, tablet, or laptop to your home PC through your self-hosted
SecondDesk server. Set up the server first with
[server/README.md](../server/README.md).

## 1. Set up your home PC (host)

1. On your home server, create a one-time key:

   ```sh
   ./desk add pc "Home PC"
   ```

   Keep the two printed values: **Server address** (`https://...`) and
   **One-time key** (1 hour, single use).

2. Install the official [Tailscale](https://tailscale.com/download) client on
   your Windows PC.
3. Open **SecondDesk** -> **This PC** -> **Away from home** -> paste both
   values -> click **Join**.
4. Note the PC's Tailscale name (for example `home-pc`) or its `100.x.x.x`
   address, and confirm **Allow connections to this PC** is on.

Host PC logins (`tag:host`) do not expire. After a PC restart, SecondDesk may
show **"Tailscale is connecting..."** for a few seconds while the VPN
reconnects.

> **LAN encryption:** WireGuard encrypts all VPN traffic end to end. To encrypt
> home-LAN traffic too, open `https://127.0.0.1:47990` on the PC ->
> **Configuration** -> **Network** -> set **LAN Encryption Mode** to
> **Required for all clients**.

## 2. Set up your phone or tablet

Install **two separate apps** on your phone or tablet:

1. **SecondDesk** (separate download from the SecondDesk releases page — not
   bundled with Tailscale).
2. The official **Tailscale** app (App Store on iPhone/iPad; Google Play Store
   or F-Droid on Android).

First, create a one-time key on your home server:

```sh
./desk add phone "My iPhone"
```

The official Tailscale mobile app cannot scan a QR code for a custom server
address and auth key. Copy and paste the two values below.

### iPhone or iPad (iOS / iPadOS)

1. Open **Tailscale** and tap the **user profile icon** (top-right) to open
   **Settings**.
2. Tap **Log in** (or tap the signed-in user if you have another account).
3. Tap the **menu** icon (top-right) and choose **Use a custom coordination
   server**.
4. Paste your **Server address** (`https://desk.example.com`) and tap
   **Log in** (close any browser sign-in page that opens).
5. Open the **top-right menu** again, choose **Use an auth key**, paste your
   **One-time key**, and confirm.
6. Approve the VPN prompt and turn Tailscale **On**.

### Android

1. Open **Tailscale** and tap the **user profile icon** (top-right) to open
   **Settings**.
2. Tap **Log in** (or **Accounts** / the signed-in user).
3. Tap the **menu** icon (three dots, top-right) and choose **Use an alternate
   server**.
4. Paste your **Server address** (`https://desk.example.com`) and confirm
   (close any browser sign-in prompt).
5. Open **Settings** -> **Accounts** (or the sign-in screen), tap the
   **three-dot menu**, choose **Use an auth key**, paste your **One-time key**,
   and confirm.
6. Approve the VPN prompt and turn Tailscale **On**.

### Connect in SecondDesk

1. Turn **Tailscale** on.
2. Open **SecondDesk** -> **Add computer** -> enter your PC's Tailscale name or
   `100.x.x.x` address.
3. Tap the PC to pair once with the 4-digit PIN (on your PC: **SecondDesk** ->
   **This PC** -> **Approve a new device**).

> **Home Wi-Fi tip:** if Tailscale works on mobile data but fails on home
> Wi-Fi, add a local DNS entry on your router for your server domain pointing
> to the server's LAN IP. See [server/README.md](../server/README.md).

## 3. Set up a laptop (viewer)

1. On your home server, run:

   ```sh
   ./desk add laptop "Travel Laptop"
   ```

2. Join the laptop:
   - **Windows:** open **SecondDesk** -> **This PC** -> **Away from home** ->
     paste both values -> **Join**. (The same tab joins a laptop as a viewer.)
   - **Linux / macOS:** save the key to a mode-`0600` file `key.txt` and run:

     ```sh
     tailscale up --login-server=https://desk.example.com \
       --auth-key=file:key.txt --accept-dns=true --accept-routes=false --timeout=30s
     rm -f key.txt
     ```

3. Open **SecondDesk** -> **Computers** -> **+ Add computer** and enter your
   PC's Tailscale name or `100.x.x.x` address.

## 4. Renewing a phone or laptop after 180 days

Phone and laptop logins expire after **180 days** (`./desk list` warns 14 days
ahead). When expired, Tailscale shows **Key expired** (or asks to log in) and
SecondDesk cannot reach your PC.

Renew with one command on your home server (same kind and label):

```sh
./desk add phone "My iPhone"
```

Paste the new one-time key into Tailscale (**Use an auth key** on mobile, or
**This PC** -> **Away from home** -> **Join** on Windows). Your device keeps
the same name and Tailscale IP for another 180 days.

## 5. If a phone or laptop is lost or stolen

1. **Cut off VPN access at once** on your home server:

   ```sh
   ./desk remove "My iPhone"
   ```

   This removes the device immediately and revokes any unused keys for that
   label. (Run `./desk list` if you need its numeric `ID`.)

2. **Unpair it in Sunshine on your PC** so it cannot reconnect on your home
   Wi-Fi either: open `https://127.0.0.1:47990` -> **PIN** -> **Unpair** the
   lost device.
