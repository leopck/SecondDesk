# Use SecondDesk Away From Home

This guide explains how to connect your phone, tablet, or laptop to your home
PC through your self-hosted SecondDesk server.

If you have not set up the home server yet, follow
[server/README.md](../server/README.md) first.

## 1. Set up your home PC (host)

1. On your home server, create a one-time key for your PC:

   ```sh
   ./desk add pc "Home PC"
   ```

   Keep the two printed values ready: **Server address** (`https://...`) and
   **One-time key** (valid for 1 hour, single use).

2. On your Windows PC, install the official
   [Tailscale](https://tailscale.com/download) client if it is not installed
   yet.
3. Open **SecondDesk** -> **This PC** -> **Away from home**.
4. Paste both values (**Server address** and **One-time key**) and click
   **Join**.
5. Note the PC's Tailscale name (for example `home-pc`) or its `100.x.x.x`
   Tailscale IP address. You will type this on your phone.
6. Confirm **Allow connections to this PC** is turned on in **This PC**.

After a PC restart, SecondDesk may show **"Tailscale is connecting..."** for a
few seconds while the VPN reconnects. Host PC logins (`tag:host`) do not
expire, so your PC stays connected even if you travel for months.

> **Encryption check:** WireGuard encrypts all VPN traffic end to end. For
> extra protection on your home LAN as well, open `https://127.0.0.1:47990` on
> the PC, go to **Configuration** -> **Network**, and set **LAN Encryption
> Mode** to **Required for all clients**.

## 2. Set up your phone or tablet

You need **two separate apps** on your phone or tablet:

1. **SecondDesk** (separate download from the SecondDesk releases page — not
   bundled with Tailscale).
2. The official **Tailscale** app:
   - **iPhone / iPad:** App Store -> **Tailscale**
   - **Android:** Google Play Store or F-Droid -> **Tailscale**

First, create a one-time key on your home server:

```sh
./desk add phone "My iPhone"
```

Note: the official Tailscale app on iOS and Android cannot scan a QR code to
set a custom server address and auth key. Copy and paste the two values below.

### On iPhone or iPad (iOS / iPadOS)

1. Open the **Tailscale** app.
2. Tap the **user profile icon** in the top-right corner to open **Settings**.
3. If you are not signed in to another tailnet, tap **Log in**. Otherwise, tap
   the signed-in user.
4. Tap the **menu** icon in the top-right corner and select
   **Use a custom coordination server**.
5. Paste your **Server address** (`https://desk.example.com`) and tap
   **Log in** (if a web sign-in page opens, close it and return to the app).
6. Open the **top-right menu** on the sign-in screen again, tap
   **Use an auth key**, paste your **One-time key**, and confirm.
7. Approve the iOS VPN profile when prompted and turn Tailscale **On**.

### On Android

1. Open the **Tailscale** app.
2. Tap the **user profile icon** in the top-right corner to open **Settings**.
3. If you are not signed in to another tailnet, tap **Log in** (or tap
   **Accounts**). Otherwise, tap the signed-in user.
4. Tap the **menu** icon (three dots) in the top-right corner and select
   **Use an alternate server**.
5. Paste your **Server address** (`https://desk.example.com`) and confirm (if a
   web sign-in prompt opens, close it and return to the app).
6. Open **Settings** -> **Accounts** (or the sign-in screen), tap the
   **three-dot menu** in the top-right corner, select **Use an auth key**, paste
   your **One-time key**, and confirm.
7. Approve the Android VPN prompt and turn Tailscale **On**.

### Connect with SecondDesk on your phone

1. Make sure **Tailscale** is turned **On** on your phone.
2. Open **SecondDesk** -> **Add computer**.
3. Type your PC's Tailscale name (for example `home-pc`) or its `100.x.x.x`
   address.
4. Tap the PC to pair once: SecondDesk shows a 4-digit PIN. On your PC, open
   **SecondDesk** -> **This PC** -> **Approve a new device** and enter the PIN.

> **Home Wi-Fi tip:** if Tailscale connects on mobile data but fails when your
> phone is on your home Wi-Fi, your router lacks hairpin NAT on TCP 443. See
> the local DNS fix in [server/README.md](../server/README.md#hairpin-nat-explained-plainly).

## 3. Set up a laptop (viewer)

1. On your home server, create a one-time viewer key:

   ```sh
   ./desk add laptop "Travel Laptop"
   ```

2. Join the laptop:
   - **Windows laptop:** open **SecondDesk** -> **This PC** -> **Away from
     home** -> paste both values -> click **Join**. (The same tab joins a
     laptop as a viewer.)
   - **Linux or macOS laptop:** save the key to a mode-`0600` file (for example
     `key.txt`) and run:

     ```sh
     tailscale up \
       --login-server=https://desk.example.com \
       --auth-key=file:key.txt \
       --accept-dns=true \
       --accept-routes=false \
       --timeout=30s
     rm -f key.txt
     ```

3. Open **SecondDesk** -> **Computers** -> **+ Add computer** and enter your
   home PC's Tailscale name or `100.x.x.x` address.

## 4. Renewing a phone or laptop after 180 days

Phone and laptop logins expire automatically after **180 days**. `./desk list`
and `./desk check` warn you starting 14 days before expiry.

- **What you see when it expires:** the Tailscale app shows **Key expired** or
  asks you to log in again, and SecondDesk cannot reach your PC.
- **How to renew (one command on your home server):** run `./desk add` with the
  same kind (`phone` or `laptop`) and the same device label:

  ```sh
  ./desk add phone "My iPhone"
  ```

- On your phone, open the Tailscale sign-in menu -> **Use an auth key** and
  paste the new one-time key. On a Windows laptop, open **SecondDesk** ->
  **This PC** -> **Away from home**, paste the server address and new key, and
  click **Join**.
- Your device keeps its existing name and Tailscale IP for another 180 days.

## 5. If a phone or laptop is lost or stolen

Do both steps right away:

### Step 1: Cut off VPN access on your home server

```sh
./desk remove "My iPhone"
```

This deletes the device from your VPN at once and revokes any unused one-time
keys created for that label. If you do not remember the exact label, run
`./desk list` first and pass either the label or its numeric `ID`.

### Step 2: Unpair the device in Sunshine on your PC

Removing the device from your VPN stops all outside access. Also unpair it in
Sunshine so it cannot connect if someone brings it onto your home Wi-Fi:

1. On your home PC, open `https://127.0.0.1:47990` in a browser.
2. Go to **PIN** (paired clients list) and click **Unpair** for the lost
   device (or unpair all devices if you are unsure which entry is the lost one,
   then re-pair your remaining devices).
