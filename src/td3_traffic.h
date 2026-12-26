#pragma once

class PS2Runtime;

// Verkehr früher auf die Straße setzen. Das Spiel gibt die Autos gruppenweise frei, sobald man durch eine unsichtbare
// Fläche fährt; viele erscheinen dann erst 100 bis 250 m voraus. Hier kommen sie, solange sie noch weit weg sind, und
// um den Vorlauf weiter hinten auf ihrem Weg: an der alten Stelle sind sie dann etwa dort, wo sie im Original stünden.
namespace td3
{
    void installTraffic(PS2Runtime &rt);
    void trafficConfigure(bool early);
}
