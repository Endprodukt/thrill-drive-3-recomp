#pragma once

#include <string>

namespace td3
{
    // Texturen exportieren und Texturpacks laden (wie im MidV Recomp), im hochauflösenden Renderer:
    //  textures/dump     jede Textur, die das Spiel zeichnet, als tex_<Hash>.png (Hash über die Farben, wie sie auf dem
    //                    Bild stehen: gleiche Texel mit anderer Palette sind ein anderes Bild); pictures.txt führt sie auf
    //  textures/replace  Bilder gleichen Namens in beliebiger Größe, lose (auch in Unterordnern) oder in ZIP-Dateien;
    //                    sie werden statt der Textur gezeichnet. Neben PNG und WebP geht tex_<Hash>.dds mit BC7
    //                    (tools/texbc7.py): das liest die Grafikkarte direkt, ohne Entpacken
    // Der Ordner "textures" liegt neben der Ini. Alpha steht in den PNGs wie üblich (255 deckend); das Spiel rechnet mit
    // 128 als deckend, umgerechnet wird beim Schreiben und Lesen.
    void texturesInit();
    // Bei jeder Änderung der Einstellungen; ein geänderter Schalter lässt alle Texturen neu laden.
    void texturesConfigure(bool exportTextures, bool usePacks);
    // Einmal je Bild: gibt exportierte Texturen zum Schreiben frei (sie warten kurz, damit keine Filmbilder herauskommen).
    // Im Rennen liest ein eigener Thread die Bilder der Packs: ein großes hält das Spiel nicht an, sondern erscheint
    // wenige Bilder später; bis dahin steht die Textur des Spiels. Sonst wird wie gehabt sofort gelesen.
    void texturesFrame(bool racing);
    // Liest textures/replace neu ein (nach dem Hineinlegen eines Packs bei laufendem Spiel).
    void texturesRescan();

    struct TextureStats
    {
        int packPictures = 0; // Bilder in textures/replace
        int replaced = 0;     // davon seit dem Start gezeichnet
        int exported = 0;     // seit dem Start geschrieben
        int known = 0;        // in textures/dump vorhanden
    };
    TextureStats textureStats();
    std::string texturesFolder();
}
