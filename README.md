# TeeNet 1.30

Lokale Ladesteuerung für die Shell Recharge Advanced 3.0: manuelles Laden, PV-Überschuss, Hausakku, Fahrzeugprofile und Ladepläne. Bedienung im Browser; ioBroker, Home Assistant und MQTT sind optional.

[Demo](https://stetastic.github.io/TeeNet/) · [Anleitung](https://stetastic.github.io/TeeNet/help.html) · [Downloads & USB-Installation](https://stetastic.github.io/TeeNet/downloads.html) · [Version 1.30](https://github.com/stetastic/TeeNet/releases/tag/v1.30)

## Hardware

| Board | Flash | Shell-RS485 |
| --- | --- | --- |
| M5Stack AtomS3 Lite + Tail485 | 8 MB | TX GPIO2 / RX GPIO1 |
| ESP32-S3 N16R8 | 16 MB | TX GPIO17 / RX GPIO18 |

AtomS3 Lite und N16R8 sind reguläre Hardwareprofile. Tail485 verbindet A, B, + und − mit dem passenden Wallbox-Anschluss. Anschlussbelegung und Versorgung vor der Installation anhand der Anleitung prüfen.

Optional: Shelly 3EM als Wallbox-Zähler, Hausanschlusszähler für PV-Laden und ein über Netzwerk angesteuertes Phasenschütz. Die Anleitung beschreibt Öffner-/Schließerkontakte und die optionale Stellungsprüfung über Phasenspannungen.

## Neu in 1.30

- Schnellere Regelung von 11 auf 6 kW in 31 statt bisher 66 Sekunden.

**Außerdem in 1.30**

- Beim Einstecken kann die Ladung automatisch mit der zuletzt auf der Übersicht gewählten Betriebsart starten. Der Autostart ist standardmäßig aktiv. Ein manueller Stopp gilt bis zum nächsten Einstecken.
- Die Übersicht zeigt beim PV-Überschussladen den automatischen Sollwert. Unter „Verbrauch“ lassen sich Soll- und Istleistung der Ladesitzung als Kurven vergleichen.
- Eine geöffnete Wallbox-Kachel lässt sich jetzt auch über den Reiter **Übersicht** schließen.

## Installieren

Vor einem Update eine Systemsicherung herunterladen. Auf bestehenden Geräten die OTA-Datei für das eigene Board unter **System & Hilfe** installieren. Eine USB-Erstinstallation ist für neue Geräte vorgesehen und kann vorhandene Daten löschen.

Der Quellcode liegt unter [firmware](firmware/). Die passende Anschlussanleitung liegt unter [firmware/main/guide.html](firmware/main/guide.html).

## Nutzung

Privates, kostenloses Projekt. Hinweise zu Installation und Betrieb stehen in der [Anleitung](https://stetastic.github.io/TeeNet/help.html). Netzanschlüsse gehören in die Hände einer Elektrofachkraft.
