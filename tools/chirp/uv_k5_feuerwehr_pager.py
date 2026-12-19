# CHIRP driver for the UV-K5 Feuerwehr Pager firmware.
#
# Copyright 2026 Lukas Wieser
# It extends CHIRP's UV-K5 driver and is licensed under the GNU General Public
# License, version 3 or later (https://www.gnu.org/licenses/gpl-3.0.html).
# SPDX-License-Identifier: GPL-3.0-or-later

from chirp import directory
from chirp import chirp_common
from chirp import errors
from chirp import settings as chirp_settings
from chirp.drivers import uvk5


_PAGER_SETTINGS_OFFSET = 0x1D10
_PAGER_SETTINGS_SIZE_V1 = 92
_PAGER_SETTINGS_SIZE_V2 = 240     # layouts 2 and 3: 236 bytes of fields + alarm_start, channel_switch, rx_power_save + padding
_PAGER_SETTINGS_MAGIC = b"NGAP"
_UPLOAD_END = 0x1E00              # the calibration at 0x1E00 is never uploaded
_UPLOAD_BLOCK = 0x80
_SEQUENCE_COUNT = 16
_SEQUENCE_SIZE = 14
_SEQUENCE_OFFSET = 12
_OFFSET_MODE = 5
_OFFSET_PIN_ENABLED = 10
_OFFSET_POST_ALARM_RX = 11
_OFFSET_ALARM_START = 236
_OFFSET_CHANNEL_SWITCH = 237      # layout 3 only
_OFFSET_RX_POWER_SAVE = 238       # layout 3 only, firmware with the receiver power saving
_OFFSET_DISPLAY_FLAGS = 239       # layout 3 only: bits 0-2 display time (index + 1), bit 3 mode switching off, bit 4 battery symbol, bits 5-7 pager volume cut
_FIRMWARE_SETTINGS_OFFSET = 0x1D00   # firmware page, read only for CHIRP
_OFFSET_DUAL_WATCH = 10              # 8 + channel number (1..200); 0-8 and 0xFF = off
_ATTRIBUTE_ZVEI_OFF = 0x20           # channel attribute bit 5 (stock "compander"): no ZVEI on this channel
_BACKLIGHT_NAMES = ("5 s", "10 s", "20 s", "30 s", "60 s", "Immer an")
_BATTERY_NAMES = ("Volt", "Symbol")
_VOLUME_NAMES = ("Voll", "-3 dB", "-6 dB", "-9 dB", "-12 dB", "-15 dB", "-18 dB", "-24 dB")
_DURATION_SECONDS = (5, 10, 15, 30, 45, 60)
_DURATION_NAMES = tuple("{} s".format(s) for s in _DURATION_SECONDS)
_ALARM_NAMES_V2 = ("440 Hz tone", "880 Hz tone", "Woop siren", "Wail siren",
                   "None (silent)", "Custom 1", "Custom 2")
_ALARM_CHOICES = _ALARM_NAMES_V2[:5]
_ALARM_START_NAMES = ("Nach 7 s ohne weitere Folge", "Wenn Squelch geschlossen")
_NAME_CHARSET = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-."   # layout 2: 10 ASCII bytes
# Layout 3: 14 characters of 6 bits (ASCII 0x20-0x5F, stored upper case)
_NAME_CHARSET_V3 = "".join(chr(c) for c in range(0x20, 0x7F))
_NAME_LENGTH_V2 = 10
_NAME_LENGTH_V3 = 14
_CODE_CHARSET = "0123456789R-"
_CODE_EMPTY = "-----"
_NIBBLE_SYMBOLS = "0123456789R"
_MODE_NAMES = ("Radio-Mode", "Pager-Mode", "Pager+Radio")
_ALARM_NAMES = ("440 Hz tone", "880 Hz tone", "Woop siren", "Wail siren",
                "Custom 1", "Custom 2")
_ZVEI_SYMBOLS = {
    2400: "0",
    1060: "1",
    1160: "2",
    1270: "3",
    1400: "4",
    1530: "5",
    1670: "6",
    1830: "7",
    2000: "8",
    2200: "9",
    2600: "R",
}


def _read_uint16(data, offset):
    return int.from_bytes(data[offset:offset + 2], "little")


def _read_uint32(data, offset):
    return int.from_bytes(data[offset:offset + 4], "little")


def _zvei_code(data, offset):
    return "".join(_ZVEI_SYMBOLS.get(_read_uint16(data, offset + i * 2), "?")
                   for i in range(5))


def _nibble_code(data, offset):
    symbols = []
    for i in range(5):
        nibble = data[offset + i // 2]
        nibble = (nibble >> 4) if i % 2 else (nibble & 0x0F)
        symbols.append(_NIBBLE_SYMBOLS[nibble] if nibble < len(_NIBBLE_SYMBOLS) else "-")
    return "".join(symbols)


def _name_bit_position(index):
    # 84 name bits: the unused nibble of code[2] (bits 20-23), then the 10 name bytes (bits 32-111)
    return 20 + index if index < 4 else 28 + index


def _decode_name_v3(entry):
    stream = int.from_bytes(bytes(entry[:14]), "little")
    chars = []
    for position in range(_NAME_LENGTH_V3):
        value = 0
        for bit in range(6):
            pos = _name_bit_position(position * 6 + bit)
            value |= ((stream >> pos) & 1) << bit
        chars.append(chr(0x20 + value))
    return "".join(chars).rstrip()


def _encode_name_v3(entry, name):
    stream = int.from_bytes(bytes(entry[:14]), "little")
    name = name.upper().ljust(_NAME_LENGTH_V3)[:_NAME_LENGTH_V3]
    for position, char in enumerate(name):
        value = ord(char) - 0x20 if 0x20 <= ord(char) <= 0x5F else 0
        for bit in range(6):
            pos = _name_bit_position(position * 6 + bit)
            stream = (stream & ~(1 << pos)) | (((value >> bit) & 1) << pos)
    return stream.to_bytes(14, "little")


def _volume_level(stored):
    """Stored volume bits to cut level (0 = default level 3, firmware setting)."""
    if stored == 0:
        return 3
    return stored - 1 if stored - 1 < 3 else stored


def _list_value(options, index, default):
    if not 0 <= index < len(options):
        index = default
    try:
        return chirp_settings.RadioSettingValueList(options, current_index=index)
    except TypeError:   # older CHIRP versions only take the current value
        return chirp_settings.RadioSettingValueList(options, options[index])


def _readonly_setting(name, label, value):
    setting_value = chirp_settings.RadioSettingValueString(
        0, 64, str(value), autopad=False)
    setting_value.set_mutable(False)
    return chirp_settings.RadioSetting(name, label, setting_value)


_CHANNEL_ATTRIBUTES_OFFSET = 0x0D60   # one byte per channel, stock UV-K5 layout


def uvk5_attribute_address(number):
    return _CHANNEL_ATTRIBUTES_OFFSET + number - 1


@directory.register
@directory.detected_by(uvk5.UVK5Radio)
class UVK5FeuerwehrPagerRadio(uvk5.UVK5Radio):
    VENDOR = "Quansheng"
    MODEL = "UV-K5 Feuerwehr Pager"

    @classmethod
    def k5_approve_firmware(cls, firmware):
        return firmware.startswith("uv-k5-pager-")

    def _get_tone(self, mem, _mem):
        # Leftover bytes from early firmware builds can hold tone modes that
        # the stock driver cannot index; show such channels without tones.
        if int(_mem.rxcodeflag) > 3 or int(_mem.txcodeflag) > 3:
            chirp_common.split_tone_decode(
                mem, ("", None, "N"), ("", None, "N"))
            return
        super()._get_tone(mem, _mem)

    def get_memory(self, number):
        mem = super().get_memory(number)
        if mem.empty or isinstance(number, str):
            return mem
        # Per-channel ZVEI switch: the firmware keeps it in attribute bit 5, which the stock
        # driver calls "compander" (not used by this firmware)
        try:
            attributes = self._mmap.get(uvk5_attribute_address(number), 1)[0]
            zvei = not (attributes & _ATTRIBUTE_ZVEI_OFF)
            mem.extra.append(chirp_settings.RadioSetting(
                "zvei", "ZVEI-Erkennung",
                chirp_settings.RadioSettingValueBoolean(zvei)))
        except Exception:   # an odd image must not break the channel list
            pass
        return mem

    def set_memory(self, memory):
        super().set_memory(memory)
        if memory.empty or isinstance(memory.number, str):
            return
        for setting in memory.extra:
            if setting.get_name() == "zvei":
                address = uvk5_attribute_address(memory.number)
                attributes = self._mmap.get(address, 1)[0]
                if bool(setting.value):
                    attributes &= ~_ATTRIBUTE_ZVEI_OFF
                else:
                    attributes |= _ATTRIBUTE_ZVEI_OFF
                self._mmap.set(address, bytes([attributes & 0xFF]))

    def get_settings(self):
        data = self._mmap.get_packed()
        start = _PAGER_SETTINGS_OFFSET
        group = chirp_settings.RadioSettingGroup("pager", "Feuerwehr Pager")

        header = data[start:start + 5]
        if len(header) < 5 or header[:4] != _PAGER_SETTINGS_MAGIC:
            group.append(_readonly_setting(
                "pager.status", "Status",
                "Keine gueltigen Pager-Einstellungen (NGAP) im Image gefunden"))
            return chirp_settings.RadioSettings(group)

        version = header[4]
        if version in (2, 3) and len(data) >= start + _PAGER_SETTINGS_SIZE_V2:
            sequences = chirp_settings.RadioSettingGroup(
                "sequences", "5-Ton-Folgen")
            self._append_settings_v2(
                group, sequences, data[start:start + _PAGER_SETTINGS_SIZE_V2], version)
            raw = data[_FIRMWARE_SETTINGS_OFFSET + _OFFSET_DUAL_WATCH]
            group.append(_readonly_setting(
                "pager.dual_watch", "Dual-Watch-Kanal (nur am Geraet aenderbar)",
                "Kanal {}".format(raw - 8) if 9 <= raw <= 208 else "Aus"))
            return chirp_settings.RadioSettings(group, sequences)
        elif version == 1 and len(data) >= start + _PAGER_SETTINGS_SIZE_V1:
            self._append_settings_v1(
                group, data[start:start + _PAGER_SETTINGS_SIZE_V1])
        else:
            group.append(_readonly_setting(
                "pager.status", "Status",
                "Unbekannte Pager-Einstellungen (Version {})".format(version)))
        return chirp_settings.RadioSettings(group)

    def _pager_version(self):
        # Layout version (2 or 3) of an editable pager block, otherwise 0
        data = self._mmap.get_packed()
        start = _PAGER_SETTINGS_OFFSET
        if (data[start:start + 4] == _PAGER_SETTINGS_MAGIC
                and data[start + 4] in (2, 3)
                and len(data) >= start + _PAGER_SETTINGS_SIZE_V2):
            return data[start + 4]
        return 0

    def _pager_write(self, offset, value):
        self._mmap.set(_PAGER_SETTINGS_OFFSET + offset, value)

    def _pager_read(self, offset):
        return self._mmap.get(_PAGER_SETTINGS_OFFSET + offset, 1)[0]

    def set_settings(self, settings):
        version = self._pager_version()
        if not version:
            return
        for element in settings:
            if not isinstance(element, chirp_settings.RadioSetting):
                self.set_settings(element)
                continue
            self._apply_setting_v2(element, version)

    def _apply_setting_v2(self, element, version):
        name = element.get_name()
        value = element.value
        if name == "pager.mode":
            self._pager_write(_OFFSET_MODE, int(value))
        elif name == "pager.post_alarm_rx":
            self._pager_write(_OFFSET_POST_ALARM_RX, 1 if bool(value) else 0)
        elif name == "pager.alarm_start":
            self._pager_write(_OFFSET_ALARM_START, int(value))
        elif name == "pager.channel_switch" and version == 3:
            # the setting is "restrict channel change"; the firmware byte means "allowed"
            self._pager_write(_OFFSET_CHANNEL_SWITCH, 0 if bool(value) else 1)
        elif name == "pager.rx_power_save" and version == 3:
            self._pager_write(_OFFSET_RX_POWER_SAVE, 1 if bool(value) else 0)
        elif name == "pager.backlight_time" and version == 3:
            flags = self._pager_read(_OFFSET_DISPLAY_FLAGS)
            flags = 0 if flags == 0xFF else flags
            self._pager_write(_OFFSET_DISPLAY_FLAGS, (flags & 0xF8) | (int(value) + 1))
        elif name == "pager.battery_symbol" and version == 3:
            flags = self._pager_read(_OFFSET_DISPLAY_FLAGS)
            flags = 0 if flags == 0xFF else flags
            self._pager_write(_OFFSET_DISPLAY_FLAGS, (flags & 0xEF) | (0x10 if int(value) else 0))
        elif name == "pager.mode_switching" and version == 3:
            flags = self._pager_read(_OFFSET_DISPLAY_FLAGS)
            flags = 0 if flags == 0xFF else flags
            self._pager_write(_OFFSET_DISPLAY_FLAGS, (flags & 0xF7) | (0 if bool(value) else 0x08))
        elif name == "pager.volume_cut" and version == 3:
            flags = self._pager_read(_OFFSET_DISPLAY_FLAGS)
            flags = 0 if flags == 0xFF else flags
            level = int(value)
            stored = 0 if level == 3 else (level + 1 if level < 3 else level)
            self._pager_write(_OFFSET_DISPLAY_FLAGS, (flags & 0x1F) | (stored << 5))
        elif name.startswith("pager.seq"):
            number, _, field = name[len("pager.seq"):].partition(".")
            if not number.isdigit() or not 1 <= int(number) <= _SEQUENCE_COUNT:
                return
            base = _SEQUENCE_OFFSET + (int(number) - 1) * _SEQUENCE_SIZE
            if field == "name":
                if version == 3:
                    entry = self._mmap.get(_PAGER_SETTINGS_OFFSET + base, _SEQUENCE_SIZE)
                    self._pager_write(base, _encode_name_v3(entry, str(value)))
                else:
                    text = str(value).rstrip().encode("ascii", errors="replace")
                    self._pager_write(base + 4, text[:_NAME_LENGTH_V2].ljust(10, b"\0"))
            elif field == "code":
                self._apply_code_v2(base, str(value))
            elif field == "alarm":
                flags = self._pager_read(base + 3)
                self._pager_write(base + 3, (flags & ~0x07) | int(value))
            elif field == "duration":
                flags = self._pager_read(base + 3)
                self._pager_write(base + 3, (flags & ~0x38) | (int(value) << 3))
            elif field == "active":
                flags = self._pager_read(base + 3)
                self._pager_write(base + 3, (flags | 0x80) if bool(value) else (flags & 0x7F))

    def _apply_code_v2(self, base, code):
        code = code.strip().upper()
        if code == _CODE_EMPTY:
            nibbles = [0x0F] * 5
        elif len(code) == 5 and "-" not in code:
            nibbles = [_NIBBLE_SYMBOLS.index(ch) for ch in code]
        else:
            raise errors.InvalidValueError(
                "Code: genau 5 Zeichen 0-9 oder R (oder {} fuer leer)".format(_CODE_EMPTY))
        raw = bytearray(self._mmap.get(_PAGER_SETTINGS_OFFSET + base, 3))
        for i, nibble in enumerate(nibbles):
            shift = (i % 2) * 4
            raw[i // 2] = (raw[i // 2] & ~(0x0F << shift)) | (nibble << shift)
        self._pager_write(base, bytes(raw))

    def sync_out(self):
        # Like the stock upload, but it also covers the pager settings at
        # 0x1D10-0x1DFF (needs firmware that accepts these writes).
        serport = self.pipe
        serport.timeout = 0.5
        status = chirp_common.Status()
        status.cur = 0
        status.max = _UPLOAD_END
        status.msg = "Uploading to radio"
        self.status_fn(status)

        firmware = uvk5._sayhello(serport)
        if not firmware:
            raise errors.RadioError("Unable to determine firmware version")
        if not self.k5_approve_firmware(firmware):
            raise errors.RadioError(
                "Firmware version is not supported by this driver")

        image = self.get_mmap()
        address = 0
        while address < _UPLOAD_END:
            block = image[address:address + _UPLOAD_BLOCK]
            if not block:
                raise errors.RadioError("Memory upload incomplete")
            uvk5._writemem(serport, block, address)
            address += _UPLOAD_BLOCK
            status.cur = address
            self.status_fn(status)

        status.msg = "Uploaded OK"
        uvk5._resetradio(serport)
        return True

    @staticmethod
    def _append_settings_v2(group, sequences, data, version=2):
        mode = data[_OFFSET_MODE]
        group.append(chirp_settings.RadioSetting(
            "pager.mode", "Betriebsmodus",
            _list_value(_MODE_NAMES, mode, 1)))
        group.append(_readonly_setting(
            "pager.pin_enabled", "PIN-Schutz (nur am Geraet aenderbar)",
            "Aktiv" if data[_OFFSET_PIN_ENABLED] else "Deaktiviert"))
        group.append(chirp_settings.RadioSetting(
            "pager.post_alarm_rx", "Nachalarm-Empfang",
            chirp_settings.RadioSettingValueBoolean(
                bool(data[_OFFSET_POST_ALARM_RX]))))
        start_mode = data[_OFFSET_ALARM_START]
        group.append(chirp_settings.RadioSetting(
            "pager.alarm_start", "Alarmverzögerung",
            _list_value(_ALARM_START_NAMES, start_mode, 1)))
        if version == 3:
            group.append(chirp_settings.RadioSetting(
                "pager.channel_switch", "Kanalwechsel sperren (AUF/AB und Ziffern)",
                chirp_settings.RadioSettingValueBoolean(
                    data[_OFFSET_CHANNEL_SWITCH] != 1)))
            group.append(chirp_settings.RadioSetting(
                "pager.rx_power_save", "Empfaenger-Sparmodus (experimentell)",
                chirp_settings.RadioSettingValueBoolean(
                    data[_OFFSET_RX_POWER_SAVE] == 1)))
            flags = data[_OFFSET_DISPLAY_FLAGS]
            if flags == 0xFF:   # erased: defaults
                flags = 0
            time_index = (flags & 0x07) - 1 if 1 <= (flags & 0x07) <= len(_BACKLIGHT_NAMES) else 1
            group.append(chirp_settings.RadioSetting(
                "pager.backlight_time", "Display-Beleuchtung nach Tastendruck",
                _list_value(_BACKLIGHT_NAMES, time_index, 1)))
            group.append(chirp_settings.RadioSetting(
                "pager.mode_switching", "Moduswechsel mit * erlauben",
                chirp_settings.RadioSettingValueBoolean(not flags & 0x08)))
            group.append(chirp_settings.RadioSetting(
                "pager.volume_cut", "Lautstaerke Pagerkanal und Alarmtoene",
                _list_value(_VOLUME_NAMES, _volume_level(flags >> 5), 3)))
            group.append(chirp_settings.RadioSetting(
                "pager.battery_symbol", "Akkuanzeige",
                _list_value(_BATTERY_NAMES, 1 if flags & 0x10 else 0, 0)))

        for index in range(_SEQUENCE_COUNT):
            offset = _SEQUENCE_OFFSET + index * _SEQUENCE_SIZE
            prefix = "pager.seq{}".format(index + 1)
            flags = data[offset + 3]
            alarm_type = flags & 0x07
            duration_index = (flags >> 3) & 0x07
            if version == 3:
                name = _decode_name_v3(data[offset:offset + _SEQUENCE_SIZE])
                charset, max_length = _NAME_CHARSET_V3, _NAME_LENGTH_V3
            else:
                name = bytes(data[offset + 4:offset + 14]).split(b"\0")[0].decode(
                    "ascii", errors="replace")
                name = "".join(ch for ch in name if ch in _NAME_CHARSET)
                charset, max_length = _NAME_CHARSET, _NAME_LENGTH_V2
            code = _nibble_code(data, offset)
            if "-" in code:
                code = _CODE_EMPTY

            folge = chirp_settings.RadioSettingGroup(
                prefix, "Folge {:02d}".format(index + 1))
            folge.append(chirp_settings.RadioSetting(
                prefix + ".name", "Name",
                chirp_settings.RadioSettingValueString(
                    0, max_length, name, autopad=False, charset=charset)))
            folge.append(chirp_settings.RadioSetting(
                prefix + ".code", "Code (R = Wiederholung, - = leer)",
                chirp_settings.RadioSettingValueString(
                    5, 5, code, autopad=False, charset=_CODE_CHARSET)))
            folge.append(chirp_settings.RadioSetting(
                prefix + ".alarm", "Alarmtyp",
                _list_value(_ALARM_CHOICES, alarm_type, 2)))
            folge.append(chirp_settings.RadioSetting(
                prefix + ".duration", "Alarmdauer",
                _list_value(_DURATION_NAMES, duration_index, 3)))
            folge.append(chirp_settings.RadioSetting(
                prefix + ".active", "Aktiv",
                chirp_settings.RadioSettingValueBoolean(bool(flags & 0x80))))
            sequences.append(folge)

    @staticmethod
    def _append_settings_v1(group, data):
        mode = data[5]
        group.append(_readonly_setting(
            "pager.mode", "Betriebsmodus",
            _MODE_NAMES[mode] if mode < len(_MODE_NAMES) else "Unbekannt ({})".format(mode)))

        for slot in range(2):
            code_offset = 6 + slot * 10
            enabled = bool(data[26 + slot])
            group.append(_readonly_setting(
                "pager.code{}".format(slot + 1), "ZVEI-Code {}".format(slot + 1),
                "{} ({})".format(_zvei_code(data, code_offset),
                                 "aktiv" if enabled else "inaktiv")))

            alarm_offset = 28 + slot * 12
            alarm_type = data[alarm_offset]
            alarm_name = (_ALARM_NAMES[alarm_type]
                          if alarm_type < len(_ALARM_NAMES)
                          else "Unbekannt ({})".format(alarm_type))
            alarm_enabled = bool(data[alarm_offset + 8])
            group.append(_readonly_setting(
                "pager.alarm{}".format(slot + 1), "Alarm fuer Code {}".format(slot + 1),
                "{} ({})".format(alarm_name, "aktiv" if alarm_enabled else "inaktiv")))
            group.append(_readonly_setting(
                "pager.alarm{}_duration".format(slot + 1), "Alarmdauer Code {} (ms)".format(slot + 1),
                _read_uint16(data, alarm_offset + 2)))
            group.append(_readonly_setting(
                "pager.alarm{}_rx".format(slot + 1), "Nachalarm-Empfang Code {} (ms)".format(slot + 1),
                _read_uint32(data, alarm_offset + 4)))

        group.append(_readonly_setting(
            "pager.pin_enabled", "PIN-Schutz",
            "Aktiv" if data[56] else "Deaktiviert"))
        group.append(_readonly_setting(
            "pager.post_alarm_rx", "Nachalarm-Empfang",
            "Aktiviert" if data[57] else "Deaktiviert"))
