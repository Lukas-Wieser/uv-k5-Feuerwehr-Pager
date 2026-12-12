# Frequenzeinstellung - Anleitung

## 🎯 Wo kann ich die Frequenz einstellen?

Die Frequenzeinstellung ist bereits im Firmware implementiert. Hier sind die Optionen:

---

## 1️⃣ **Aktuelle Einstellung (Standard)**

**Standard-Frequenz:** `145.500 MHz` (Aktivfunk)

Die Frequenz ist in `src/settings.c` definiert:
```c
gSettings.frequency  = 14550000;  // 145.500 MHz
```

---

## 2️⃣ **Frequenz im Radio ändern (Nach dem Flashen)**

Sobald Sie die Firmware auf das UV-K5 geflasht haben, können Sie die Frequenz direkt am Radio ändern:

### **Über die Zahlenpad-Eingabe:**
1. Drücken Sie auf dem Radio eine **beliebige Ziffer (0-9)**
2. Geben Sie die Frequenz ein:
   - **Die ersten 3 Ziffern:** MHz (z.B. 145 = 145 MHz)
   - **Die letzten 4 Ziffern:** kHz (z.B. 5000 = 500.0 kHz)
   - **Beispiel:** `1455000` für `145.500 MHz`

3. Drücken Sie **MENU** um die Frequenz zu bestätigen
4. Die neue Frequenz wird sofort aktiviert

### **Über UP/DOWN Tasten:**
- **UP-Taste:** Frequenz erhöhen (um einen Schritt, z.B. 12.5 kHz)
- **DOWN-Taste:** Frequenz verringern
- **MENU-Taste (kurz):** Schritt-Größe ändern (12.5 kHz, 25 kHz, etc.)

---

## 3️⃣ **Frequenz per UART/Console ändern**

Wenn Sie eine serielle Verbindung haben:
```
t 14550000
```
(Frequenz in 10 Hz Einheiten, dezimal)

---

## 4️⃣ **Frequenz im Quellcode ändern (Vor dem Flashen)**

Wenn Sie eine andere Standard-Frequenz haben möchten:

### **Datei:** `src/settings.c` Zeile 14

**Aktuell:**
```c
gSettings.frequency  = 14550000;  // 145.500 MHz
```

**Ändern zu (Beispiel: 162.550 MHz für NOAA/Weather):**
```c
gSettings.frequency  = 16255000;  // 162.550 MHz
```

**Konvertierung:**
- Frequenz in MHz × 100 = Wert
- Beispiel: `145.500 × 100 = 14550000` (entspricht 145.500 MHz)

### **Dann neu kompilieren:**
```bash
python3 build.py
# Neu flashen mit: uvflash write build/k5-minimal.bin
```

---

## 5️⃣ **Gültige Frequenzbereiche**

Das Radio unterstützt diese Bereiche:

| Bereich | Minimum | Maximum |
|---------|---------|---------|
| **UHF** | 18 MHz | 630 MHz |
| **VHF** | 840 MHz | 1300 MHz |

**Lücke:** 630-840 MHz (nicht unterstützt)

**Beispiele gültiger Frequenzen:**
- `1450000` = 14.500 MHz (UHF)
- `14550000` = 145.500 MHz (2m Amateur)
- `16255000` = 162.550 MHz (NOAA/Weather)
- `43290000` = 432.900 MHz (70cm Amateur)

---

## 🔧 **Für die Feuerwehr-Anwendung**

Welche Frequenz benötigen Sie für die Feuerwehr?

### **Typische Feuerwehr-Frequenzen (Deutschland):**
- **173.5625 MHz** → `17356250` (Betriebsfunk)
- **173.5750 MHz** → `17357500`
- **173.5875 MHz** → `17358750`
- **173.6000 MHz** → `17360000`

### **Einstellung für Feuerwehr (Beispiel 173.5625 MHz):**

**Option 1: Im Code (vor dem Flashen):**
```c
// src/settings.c Zeile 14
gSettings.frequency  = 17356250;  // 173.5625 MHz
```

**Option 2: Nach dem Flashen am Radio:**
1. Drücken Sie **1 7 3 5 6 2 5**
2. Drücken Sie **MENU** zum Bestätigen

---

## 📝 **Checkliste**

- [ ] Welche Frequenz brauche ich? (z.B. 173.5625 MHz = `17356250`)
- [ ] Frequenz im Code ändern (optional, `src/settings.c` Zeile 14) ODER am Radio nach dem Flashen
- [ ] Firmware neu kompilieren: `python3 build.py`
- [ ] Mit `uvflash` auf UV-K5 flashen
- [ ] Am Radio-Display prüfen, dass die richtige Frequenz angezeigt wird

---

## ❓ **FAQ**

**F: Kann ich mehrere Frequenzen speichern?**
A: Derzeit unterstützt die Firmware eine Frequenz. Für mehrere Kanäle müsste der Code erweitert werden (z.B. Array von Kanälen mit Channel-Selection-Menu).

**F: Wird die Frequenz nach dem Ausschalten beibehalten?**
A: Ja! Die Frequenz wird im EEPROM gespeichert und beim Neustart wiederhergestellt.

**F: Wie speichere ich die Frequenz dauerhaft?**
A: Automatisch! Jede Frequenzänderung wird sofort im EEPROM gespeichert.

**F: Kann ich die Frequenz auch während des Betriebs ändern?**
A: Ja, durch Zahlenpad-Eingabe oder UP/DOWN Tasten.

---

## 🔗 **Weitere Informationen**

- **Datei:** `src/settings.h` - Settings Struktur
- **Datei:** `src/settings.c` - Standard-Einstellungen (Zeile 14)
- **Datei:** `src/radio.c` - Frequenz-Validierung
- **Datei:** `src/app.c` - Frequenzeingabe-Interface

---

**Benötigen Sie eine andere Standardfrequenz? Lassen Sie mich wissen, und ich stelle sie für Sie ein!**
