package main

import (
	"flag"
	"fmt"
	"log"
	"os"
	"os/signal"
	"syscall"
	"time"
	u "uhwmon/bindings/go"
)

func run() error {
	name := flag.String("name", fmt.Sprintf("uhwmon_test_%d", os.Getpid()), "unique device name")
	expiry := flag.Duration("expiry", 10*time.Second, "snapshot expiry")
	flag.Parse()

	channels := []u.Sensor{
		{
			Kind:  u.Temperature,
			Label: "Coolant",
		},
		{
			Kind:  u.Fan,
			Label: "Pump",
		},
		{
			Kind:  u.Fan,
			Label: "Radiator Fan 1",
		},
		{
			Kind:  u.Voltage,
			Label: "12V Rail",
		},
		{
			Kind:  u.Current,
			Label: "12V Current",
		},
		{
			Kind:  u.Power,
			Label: "PSU Output",
		},
		{
			Kind:  u.Energy,
			Label: "PSU Energy",
		},
		{
			Kind:  u.Humidity,
			Label: "Humidity",
		},
		{
			Kind:  u.Frequency,
			Label: "Clock",
		},
	}
	d, err := u.Register(*name, channels, *expiry)
	if err != nil {
		return err
	}
	defer d.Close()

	signals := make(chan os.Signal, 1)
	signal.Notify(signals, syscall.SIGINT, syscall.SIGTERM)
	defer signal.Stop(signals)

	ticker := time.NewTicker(time.Second)
	defer ticker.Stop()

	var temp int64 = 32500
	var energy int64

	for {
		raw := []int64{temp, 2400, 850, 12080, 40100, 482000000, energy, 47500, 24000000}
		values := make([]u.Measurement, len(raw))

		for i, v := range raw {
			values[i] = u.Measurement{Value: v, Valid: true}
		}

		if err := d.Update(values); err != nil {
			return err
		}

		select {
		case <-signals:
			return nil
		case <-ticker.C:
		}
		temp += 250

		if temp > 40000 {
			temp = 30000
		}

		energy += 482000000
	}
}

func main() {
	if err := run(); err != nil {
		log.Fatal(err)
	}
}
