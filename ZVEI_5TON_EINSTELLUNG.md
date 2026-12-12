# ZVEI 5-Ton Folge Einstellung - Anleitung

## 🎯 Wo und wie kann ich die 5-Ton Folge einstellen?

Die **ZVEI 5-Ton Sequenzen** (Alarmcodes) können auf **mehreren Wegen** eingestellt werden:

---

## 1️⃣ **Über das Admin-Menü am Radio (Empfohlen)**

Dies ist die benutzerfreundlichste Methode nach dem Flashen:

### **Schritt 1: Admin-Menü öffnen**
- Drücken Sie **lange auf MENU** (länger halten, nicht kurz drücken)
- Geben Sie die **PIN: 1234** ein (Standard)
- Drücken Sie **OK**

### **Schritt 2: Zu "Configure ZVEI Code 1" navigieren**
- Verwenden Sie **UP/DOWN** Pfeile zum Navigieren
- Wählen Sie **"Configure ZVEI Code 1"**
- Drücken Sie **OK**

### **Schritt 3: 5 Töne nacheinander eingeben**
Für jeden Ton (1-5) werden Sie aufgefordert, eine Frequenz einzugeben:

**Verfügbare ZVEI Frequenzen (Hz):**
```
1124 Hz    (Freq 1)
1197 Hz    (Freq 2)
1275 Hz    (Freq 3)
1358 Hz    (Freq 4)
1440 Hz    (Freq 5)
1550 Hz    (Freq 6)
1981 Hz    (Freq 7)
```

**Beispiel-Code 1 (Standard Feuerwehr-Alarmierung):**
- Ton 1: **1124 Hz**
- Ton 2: **1197 Hz**
- Ton 3: **1275 Hz**
- Ton 4: **1358 Hz**
- Ton 5: **1440 Hz**

**Beispiel-Code 2 (Alternative):**
- Ton 1: **1124 Hz**
- Ton 2: **1197 Hz**
- Ton 3: **1275 Hz**
- Ton 4: **1358 Hz**
- Ton 5: **1550 Hz**

### **Schritt 4: Alarm-Typ wählen**
Nach der Code-Eingabe wählen Sie den Alarm-Typ:
- **Tone1:** 800 Hz einfacher Ton
- **Tone2:** 1200 Hz einfacher Ton
- **Siren:** Heulton (alterniert 800/1200 Hz)

### **Schritt 5: Speichern**
- Drücken Sie **OK/MENU** zum Speichern
- Die Einstellung wird automatisch im EEPROM gespeichert

---

## 2️⃣ **Im Quellcode (vor dem Flashen) - Für feste Codes**

Wenn Sie die 5-Ton Folgen vor dem Kompilieren festlegen möchten:

### **Datei:** `src/settings_pager.c` Zeile 16-48

**Aktuell (Standard):**
```c
static void DefaultSettings(void)
{
	// ... andere Einstellungen ...

	// Default ZVEI codes (not set) - LEER
	memset(gSettingsPager.target_code, 0, sizeof(gSettingsPager.target_code));

	// No codes enabled by default
	gSettingsPager.code_enabled[0] = false;
	gSettingsPager.code_enabled[1] = false;
}
```

**Ändern zu (Beispiel: Code 1 für Feuerwehr aktivieren):**
```c
static void DefaultSettings(void)
{
	gSettingsPager.magic = SETTINGS_PAGER_MAGIC;
	gSettingsPager.version = 1;
	gSettingsPager.mode = PAGER_MODE_STANDARD;  // Standard mode (silent)

	// ZVEI Code 1: 1124, 1197, 1275, 1358, 1440 Hz
	gSettingsPager.target_code[0].tone1 = 1124;
	gSettingsPager.target_code[0].tone2 = 1197;
	gSettingsPager.target_code[0].tone3 = 1275;
	gSettingsPager.target_code[0].tone4 = 1358;
	gSettingsPager.target_code[0].tone5 = 1440;
	gSettingsPager.code_enabled[0] = true;  // Aktivieren

	// ZVEI Code 2: 1124, 1197, 1275, 1358, 1550 Hz (optional)
	gSettingsPager.target_code[1].tone1 = 1124;
	gSettingsPager.target_code[1].tone2 = 1197;
	gSettingsPager.target_code[1].tone3 = 1275;
	gSettingsPager.target_code[1].tone4 = 1358;
	gSettingsPager.target_code[1].tone5 = 1550;
	gSettingsPager.code_enabled[1] = true;  // Aktivieren

	// Alarm-Konfiguration
	gSettingsPager.alarm_config[0].type = 2;  // SIREN_WOOP
	gSettingsPager.alarm_config[0].duration_ms = 30000;  // 30 Sekunden
	gSettingsPager.alarm_config[0].post_alarm_rx_ms = 300000;  // 5 Minuten RX
	gSettingsPager.alarm_config[0].enabled = true;

	gSettingsPager.alarm_config[1].type = 3;  // SIREN_WAIL
	gSettingsPager.alarm_config[1].duration_ms = 30000;
	gSettingsPager.alarm_config[1].post_alarm_rx_ms = 300000;
	gSettingsPager.alarm_config[1].enabled = true;

	// Admin PIN (Standard: 1234)
	gSettingsPager.admin_pin.pin[0] = 1;
	gSettingsPager.admin_pin.pin[1] = 2;
	gSettingsPager.admin_pin.pin[2] = 3;
	gSettingsPager.admin_pin.pin[3] = 4;
	gSettingsPager.admin_pin.enabled = true;

	gSettingsPager.enable_post_alarm_rx = true;
}
```

### **Dann neu kompilieren:**
```bash
python3 build.py
# Neu flashen mit: uvflash write build/k5-minimal.bin
```

---

## 3️⃣ **Programmatisch ändern**

Wenn Sie die Codes zur Laufzeit ändern möchten (im eigenen Code):

```c
#include "settings_pager.h"
#include "zvei.h"

// Codes ändern
gSettingsPager.target_code[0].tone1 = 1124;
gSettingsPager.target_code[0].tone2 = 1197;
gSettingsPager.target_code[0].tone3 = 1275;
gSettingsPager.target_code[0].tone4 = 1358;
gSettingsPager.target_code[0].tone5 = 1440;
gSettingsPager.code_enabled[0] = true;

// Speichern
SETTINGS_PAGER_Save();
```

---

## 📋 **Aktuelle Struktur der 5-Ton Codes**

**Datei:** `src/zvei.h` Zeile 26-32

```c
typedef struct {
	uint16_t tone1;  // frequency 1 (Hz)
	uint16_t tone2;  // frequency 2 (Hz)
	uint16_t tone3;  // frequency 3 (Hz)
	uint16_t tone4;  // frequency 4 (Hz)
	uint16_t tone5;  // frequency 5 (Hz)
} ZVEI_Code_t;
```

**Im Settings gespeichert:**
```c
// 2 verschiedene ZVEI Codes möglich
ZVEI_Code_t target_code[2];  // Code 1 und Code 2
bool        code_enabled[2]; // jeweils aktiviert/deaktiviert
```

---

## 🎯 **Standard ZVEI Frequenzen (Deutschland)**

Alle verfügbaren Töne sind in `src/zvei.h` definiert:

```
1124 Hz  ← Häufig in Alarmierungen
1197 Hz  ← Häufig in Alarmierungen
1275 Hz  ← Häufig in Alarmierungen
1358 Hz  ← Häufig in Alarmierungen
1440 Hz  ← Häufig in Alarmierungen
1550 Hz  ← Alternative
1981 Hz  ← Selten
```

---

## 🚒 **Typische Feuerwehr-Codes (Beispiele)**

### **Alarmierungscode 1 (Standard):**
```
1124 → 1197 → 1275 → 1358 → 1440 Hz
```

### **Alarmierungscode 2 (Alternative):**
```
1124 → 1197 → 1275 → 1358 → 1550 Hz
```

### **Alarmierungscode 3 (Variante):**
```
1124 → 1197 → 1275 → 1358 → 1981 Hz
```

---

## ⏱️ **Timing der 5-Ton Folge**

Jeder Ton hat folgende Charakteristiken (definiert in `src/zvei.h`):

```c
#define ZVEI_TONE_DURATION_MIN_MS   80    // Min 80ms pro Ton
#define ZVEI_TONE_DURATION_MAX_MS  150    // Max 150ms pro Ton
#define ZVEI_PAUSE_DURATION_MAX_MS   50   // Pause ~20ms zwischen Tönen
#define ZVEI_FREQ_TOLERANCE_PCT      2    // ±2% Frequenz-Toleranz
```

**Timing-Beispiel:**
```
Ton 1 (100ms) → Pause (20ms) → Ton 2 (100ms) → ... → Ton 5 (100ms)
= ~600ms total für komplette Sequenz
```

---

## 📊 **Aktuelle Einstellungen nach dem Flashen**

**Standard (Default):**
- Modus: `PAGER_MODE_DISABLED` (deaktiviert)
- Code 1: Leer (nicht gesetzt)
- Code 2: Leer (nicht gesetzt)
- Beide Codes: Deaktiviert
- Admin PIN: `1234` (kann geändert werden)

**Sie müssen also:**
1. Admin-Menü öffnen (lange MENU)
2. PIN eingeben (1234)
3. Die Codes über die Menü einstellen ODER
4. Den Code im Quellcode voreinstellen

---

## 🔧 **Checkliste für die Einstellung**

- [ ] Welche 5 Frequenzen brauche ich? (z.B. 1124, 1197, 1275, 1358, 1440)
- [ ] Wie viele verschiedene Codes? (1 oder 2)
- [ ] Welche Alarm-Art? (Tone1, Tone2, Siren)
- [ ] Wenn voreinstellen: `src/settings_pager.c` Zeile 16-48 ändern
- [ ] Wenn nach dem Flashen: Admin-Menü verwenden (lange MENU, PIN 1234)
- [ ] Neu kompilieren: `python3 build.py`
- [ ] Flashen: `uvflash write build/k5-minimal.bin`
- [ ] Am Radio testen: 5-Ton Sequenz senden → Alarm sollte triggern

---

## ❓ **FAQ**

**F: Kann ich mehr als 2 Codes haben?**
A: Derzeit werden max. 2 Codes unterstützt. Um mehr zu unterstützen, müsste die `SettingsPager_t` Struktur erweitert werden.

**F: Werden die Codes gespeichert?**
A: Ja! Sie werden im EEPROM gespeichert und bleiben nach dem Ausschalten erhalten.

**F: Kann ich die Codes zur Laufzeit ändern?**
A: Ja, über das Admin-Menü (lange MENU) oder programmatisch mit `SETTINGS_PAGER_Save()`.

**F: Wie teste ich, ob die Codes richtig sind?**
A: Senden Sie eine 5-Ton Sequenz mit der richtigen Frequenzfolge und Timing. Der Alarm sollte innerhalb 1 Sekunde triggern.

**F: Was passiert bei falscher Frequenz?**
A: Mit ±2% Toleranz sollte kleine Abweichungen OK sein. Große Abweichungen führen zu "No Match".

---

## 🔗 **Wichtige Dateien**

| Datei | Zweck |
|-------|-------|
| `src/zvei.h` | ZVEI Strukturen & Frequenzen |
| `src/zvei.c` | ZVEI Detector Implementation (STUB) |
| `src/settings_pager.h` | Pager Settings Struktur |
| `src/settings_pager.c` | Pager Settings Standard (Zeile 16-48) |
| `src/menu_pager.c` | Admin-Menü Code-Eingabe |
| `src/app.c` | Haupt-App integriert Pager |

---

**Benötigen Sie spezifische 5-Ton Codes voreinstellt? Lassen Sie mich wissen!** 🚒
