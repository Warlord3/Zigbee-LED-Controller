# LED-Controller-Gehäuse

`Assembly.scasm` enthält die Gehäusekörper `Bottom` und `Cover` sowie die
Platine aus `ZigbeeLedController.step` in der Einbaulage. Beide Schraubklemmen
bleiben von oben und seitlich zugänglich.

Die Baugruppe `Assembly.scasm` hat je zwei bündig im Gehäuserand liegende
Rastlaschen pro Längsseite am Cover und zugehörige Rasttaschen im Bottom.
Die Benutzerparameter `clip_width` und `clip_thickness` bestimmen die Breite
und Dicke aller vier Laschen (standardmäßig 6 mm beziehungsweise 1,5 mm).
Seitlich und hinter den Laschen sind nominal 0,3 mm Spiel vorgesehen. Den Deckel
gleichmäßig aufdrücken, bis alle vier Laschen einrasten. Zum Öffnen die
Laschen an den Schlitzen mit einem dünnen Werkzeug vorsichtig nach außen
heben.

Für den 3D-Druck die Körper einzeln exportieren. Die Grundplatte mit der
Außenseite und den Deckel mit der Oberseite auf das Druckbett legen.
Passungen und Rastfedern vor dem endgültigen Einsatz
mit einem Probedruck prüfen und gegebenenfalls an Drucker und Material anpassen.
Insbesondere die Überhänge der Rastlaschen und ihre dauerhafte Federwirkung
sind abhängig von Druckausrichtung, Material und Druckeinstellungen zu prüfen.
Einrastkraft und Bruchfestigkeit durch wiederholtes vorsichtiges Ein- und
Ausrasten am Probedruck prüfen.

Die Klemmenöffnungen sind absichtlich offen: Das Gehäuse bietet dort keinen
Berührungs-, Staub- oder Wasserschutz. Die Eignung für die tatsächlich
verwendete Versorgung und Umgebung muss separat geprüft werden.
