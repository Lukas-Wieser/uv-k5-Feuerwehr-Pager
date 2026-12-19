# CHIRP programming

The pager firmware exposes the UV-K5 EEPROM programming protocol used by CHIRP,
with a firmware-specific CHIRP module so the firmware is identified correctly.

## Load the driver

1. In CHIRP, enable **Help > Developer Mode** if **File > Load Module** is not
   available, then restart CHIRP.
2. Select **File > Load Module** and open `uv_k5_feuerwehr_pager.py` from this
   directory.
3. In **Download From Radio** choose **Quansheng > UV-K5**. The module is not
   listed separately: CHIRP recognises the pager by its firmware ID and switches
   to **UV-K5 Feuerwehr Pager** automatically (shown in the image tab title).
   The stock CHIRP driver would treat the unknown firmware as restricted and
   block uploads, so load the module before connecting.
4. Use **Download From Radio** first, edit channel memories, then **Upload To
   Radio**.

The driver's **Settings** tab has two pages: **Feuerwehr Pager** (mode, post-alarm
reception, alarm delay; the PIN state is shown read-only) and **5-Ton-Folgen**
(16 sequences, each with name, code, alarm type, alarm duration and active flag).
Codes are entered as five characters `0-9` or `R`, `-----` means empty.
As on the radio, a repeated digit is sent as `R`; enter `30112` or `301R2` as
you prefer, the firmware expects the repeat tone either way. Changes are
uploaded together with the channels (EEPROM 0x1D10-0x1DFF) and need this
firmware version or newer; the firmware reloads them right after the upload.
The PIN and the dual watch channel (Settings > Feuerwehr Pager, read only) are only editable on the radio.
Each channel has an extra setting **ZVEI-Erkennung** (on by default): with it off the firmware ignores
5-tone codes on that channel and, in Pager-Mode with dual watch, does not visit it unless the other channel
is also needed. It is stored in the channel attribute bit that stock CHIRP calls "compander"; the ZVEI
setting wins if both disagree.
The PIN is only editable on the radio. If an existing image
was created with the generic UV-K5 driver, load this module and download a fresh
image from the radio so CHIRP identifies it as **UV-K5 Feuerwehr Pager**.

The driver programs the standard UV-K5 memories 1-200, including their channel
names. Channel names and receive frequencies are used by the pager. Transmit
settings in a CHIRP image do not enable transmission in this receive-only
firmware.

CHIRP uploads EEPROM addresses 0x0000-0x1CFF and the pager settings at
0x1D10-0x1DFF. The firmware settings page at 0x1D00-0x1D0F (selected channel,
squelch) is acknowledged but not overwritten, and the factory calibration at
0x1E00-0x1FFF is never touched.

The firmware has no built-in channels: it uses the channels programmed in the
radio and keeps them across firmware updates. Program at least one channel with
CHIRP; the first programmed channel is selected on first start. Modulation (FM/AM)
and bandwidth (wide/narrow) of the channel are applied to the receiver.

Channels written by early firmware builds can contain leftover bytes (for
example a frequency of 0.00001 MHz or odd tone/mode values in channels 1-7).
The pager only uses frequency and name, but CHIRP shows these values and rejects
such rows on CSV import. Delete or overwrite these rows in CHIRP and upload the
image once.

## Select the active channel on the radio

Long-press **MENU**, enter the admin PIN (default `1234`), choose **3-Channel**,
move through programmed channels with **UP/DOWN**, and press **MENU** to select.
The selected channel name and frequency are shown on the home screen, together
with modulation and bandwidth. Numeric
frequency entry, tuning step, modulation and bandwidth changes are locked from
the home screen. Adjust squelch with the two side keys below PTT: the upper key
raises the level and the lower key lowers it. In Pager+Radio mode, level 0 keeps
the audio open continuously.
