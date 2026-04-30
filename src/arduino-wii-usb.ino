#include <WiiChuck.h>
#include <HID-Project.h>

Accessory nunchuck1;

void setup() {
    Serial.begin(115200);
    nunchuck1.begin();
    if (nunchuck1.type == Unknown) {
        /** If the device isn't auto-detected, set the type explicatly
         * 	NUNCHUCK,
         WIICLASSIC,
         GuitarHeroController,
         GuitarHeroWorldTourDrums,
         DrumController,
         DrawsomeTablet,
         Turntable
         */
        nunchuck1.type = NUNCHUCK;
    }
}

void updateGamepad() {
    Gamepad.releaseAll();

    
}

void loop() {
    Serial.println("-------------------------------------------");
    nunchuck1.readData();    // Read inputs and update maps
    updateGamepad();
    nunchuck1.printInputs(); // Print all inputs
}
