# Atlavox M1 terminal chat

**Keep a copy of each contact card.** The terminal holds 100 contacts. It
saves changes after five seconds and retries failed saves after five minutes.
Fresh radio settings use the USA/Canada Recommended profile. Confirm the
profile, antenna, power and duty cycle before authorizing transmission.

1. Install `RAK_4631_terminal_chat`. Open the
   [flasher's **Console**](installation.md#connect-after-flashing) and enter
   `help`. If the web console holds back a reply, enter `ver` or use a 115200
   baud terminal.
2. Check `clock` and advance it with `time <epoch-seconds>` if needed. Set your
   name with `set name <name>`. It starts as `NONAME` on blank storage. No
   recipient is selected.
3. Check `get radio`, `get tx` and `get lora.tx`. Follow the
   [radio setup steps](radio_presets.md#enable-transmission). Power cycle after
   changing the radio profile or power. This console has no reboot command.
4. Exchange contact cards or use `advert` to announce yourself locally. Run
   `list`, select a contact with `to <name-prefix>`, then use `send <text>`.
   Check for an acknowledgment.

| Command | Effect |
| --- | --- |
| `ver` | Show the firmware version. |
| `set radio <MHz>,<kHz>,<SF>,<CR>`, `set freq <MHz>`, `set tx <dBm>` | Save a profile, frequency or transmit power. |
| `lora tx confirm`, `lora tx off` | Enable the checked profile or [stop transmission](radio_presets.md#stop-transmitting). |
| `set af <factor>` | Change the saved airtime factor. It starts at 1 (50%). |
| `set lat <degrees>`, `set lon <degrees>` | Set advert coordinates in degrees. Both start at zero. |
| `card`, `import <card>` | Show your contact card or import another one. |
| `list [count]`, `to` | List recent contacts or check the selected recipient. |
| `reset path` | Clear the selected contact's route and save immediately. Look for `Done`. |
| `public <text>` | Send to Public. Anyone can read it. |
