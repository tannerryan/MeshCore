# Atlavox M1 terminal chat

**Keep a copy of each contact card.** The terminal holds 100 contacts. It
saves most contact changes after five seconds and retries failed saves after
five minutes.

Fresh radio settings use the USA/Canada Recommended profile. Confirm the
profile, antenna, power and duty cycle before authorizing transmission.

1. Install `RAK_4631_terminal_chat`. Open the
   [flasher's **Console**](installation.md#connect-after-flashing) and enter
   `help`. If the web console holds back a reply, enter `ver` or use a 115200
   baud terminal.
2. Check `clock` and advance it with `time <epoch-seconds>` if needed. Set your
   name with `set name <name>`. The factory name is `Terminal` followed by
   eight public-key hex digits. No recipient is selected.
3. Check `get radio`, `get tx` and `get lora.tx`. Follow the
   [radio setup steps](radio_presets.md#enable-transmission). Power cycle after
   changing the radio profile or power. This console has no reboot command.
4. Exchange contact cards or use `advert` to announce yourself locally. Run
   `list`, select a contact with `to <name-prefix>`, then use `send <text>`.
   Check for an acknowledgment.

| Command | Effect |
| --- | --- |
| `help`, `ver` | List commands or show the firmware version. |
| `set name <name>` | Save a name of up to 31 bytes. Adverts and cards use up to 23 name bytes when carrying position. |
| `clock`, `time <epoch-seconds>` | Read the mesh clock or set Unix time. |
| `get radio.health` | Read radio health counters for the current boot. |
| `set radio <MHz>,<kHz>,<SF>,<CR>`, `set freq <MHz>`, `set tx <dBm>` | Save a profile, frequency or transmit power. |
| `lora tx confirm`, `lora tx off` | Enable the checked profile or [stop transmission](radio_presets.md#stop-transmitting). |
| `get dutycycle`, `set dutycycle <percent>` | Read or save a duty cycle from 0.1 to 100%. The default long-term budget refill rate is 50%. |
| `set lat <degrees>`, `set lon <degrees>` | Save coordinates in decimal degrees. Latitude accepts −90 to 90 and longitude −180 to 180. Both start at zero. |
| `get advert.loc`, `set advert.loc none`, `set advert.loc prefs` | Read or set the saved location policy. `none` is the default for radio adverts and contact cards. `prefs` explicitly shares the configured coordinates. |
| `card`, `import <card>` | Show your contact card or import another one. |
| `list [count]`, `to` | List recent contacts or check the selected recipient. |
| `reset path` | Clear the selected contact's route and save immediately. Look for `Done`. |
| `send <text>`, `public <text>` | Send to the selected contact or to Public. Public shares its fixed channel key. |

The terminal uses a four-second AGC reset interval. Its contact list and radio
settings are saved. The selected recipient, radio queues and outstanding ACK
clear on restart.
