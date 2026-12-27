// Was der Mac zusätzlich zur gemeinsamen Schnittstelle (platform/win/ddj_win.h) braucht.
#pragma once
void ctl_pump(double seconds);          // im Hauptfaden statt Sleep: nur so erfährt CoreMIDI von neu angesteckten Geräten
void usb_list();                        // nennt angeschlossene Controller mit HID, öffnet und sendet nichts
