import * as m from 'zigbee-herdsman-converters/lib/modernExtend';

export default {
    // Diese beiden Werte findest du in Zigbee2MQTT unter dem Gerät -> Tab "Über" (About)
    zigbeeModel: ['RGBW-Controller', 'RGBW-CONTROLLER'],
    model: 'RGBW-CONTROLLER',
    vendor: 'Jan Eric Traut',
    description: 'Eigener RGBW LED-Controller',
    ota: true,

    // Aktiviert standardmäßig Ein/Aus, Helligkeit, Farbe (XY/HS) und Farbtemperatur
    extend: [
        m.light({
            colorTemp: { range: [153, 500] }, // Mired-Bereich (ggf. anpassen)
            color: { modes: ['xy', 'hs'] },  // Unterstützte Farbmodi

        }),
    ],
};