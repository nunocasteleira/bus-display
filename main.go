package main

import (
	"machine"
	"time"
)

var buzzer = machine.GPIO21

func beep(count int) {
	for i := 0; i < count; i++ {
		for j := 0; j < 200; j++ {
			buzzer.High()
			time.Sleep(500 * time.Microsecond)
			buzzer.Low()
			time.Sleep(500 * time.Microsecond)
		}
		time.Sleep(100 * time.Millisecond)
	}
}

func main() {
	buzzer.Configure(machine.PinConfig{Mode: machine.PinOutput})
	beep(1) // Started

	// Only configure power-related pins first
	epdPWR := machine.GPIO45
	epdOE := machine.GPIO15  // Output enable
	epdSPV := machine.GPIO17 // Start pulse vertical

	epdPWR.Configure(machine.PinConfig{Mode: machine.PinOutput})
	epdOE.Configure(machine.PinConfig{Mode: machine.PinOutput})
	epdSPV.Configure(machine.PinConfig{Mode: machine.PinOutput})

	// Start with all low
	epdPWR.Low()
	epdOE.Low()
	epdSPV.Low()

	beep(2) // Pins configured

	// Power sequence (from M5GFX)
	epdOE.High()
	time.Sleep(1 * time.Millisecond)

	epdPWR.High()
	time.Sleep(1 * time.Millisecond)

	epdSPV.High()
	time.Sleep(10 * time.Millisecond)

	beep(3) // Power on complete - display should now have power

	// Keep running
	for {
		time.Sleep(2 * time.Second)
		beep(1)
	}
}
