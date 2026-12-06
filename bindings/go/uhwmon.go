// SPDX-License-Identifier: GPL-2.0-only
//go:build linux

// Package uhwmon publishes cached measurements through /dev/uhwmon.
package uhwmon

import (
	"encoding/binary"
	"fmt"
	"io"
	"os"
	"sync"
	"time"
)

type Kind uint32

const (
	Temperature Kind = iota + 1
	Fan
	Voltage
	Current
	Power
	Energy
	Humidity
	Frequency
)
const Version = 2
const MaxChannels = 64

type Sensor struct {
	Kind  Kind
	Label string
}
type Measurement struct {
	Value int64
	Valid bool
}
type Device struct {
	mu    sync.Mutex
	file  *os.File
	count int
}

func header(op, count, reserved uint32, size int) []byte {
	b := make([]byte, size)
	binary.NativeEndian.PutUint32(b, Version)
	binary.NativeEndian.PutUint32(b[4:], op)
	binary.NativeEndian.PutUint32(b[8:], count)
	binary.NativeEndian.PutUint32(b[12:], reserved)
	return b
}

func createMessage(name string, channels []Sensor, expiry time.Duration) ([]byte, error) {
	if len(name) == 0 || len(name) > 63 || len(channels) == 0 || len(channels) > MaxChannels || expiry < 100*time.Millisecond || expiry > 600*time.Second || expiry%time.Millisecond != 0 {
		return nil, fmt.Errorf("invalid name, channel count or expiry")
	}
	for _, c := range name {
		if !(c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || c == '_') {
			return nil, fmt.Errorf("invalid device name")
		}
	}
	b := header(1, uint32(len(channels)), uint32(expiry/time.Millisecond), 80+72*len(channels))
	copy(b[16:80], name)
	for i, s := range channels {
		if s.Kind < Temperature || s.Kind > Frequency || len(s.Label) == 0 || len(s.Label) > 63 {
			return nil, fmt.Errorf("invalid channel %d", i)
		}
		for _, c := range []byte(s.Label) {
			if c < 32 || c == 127 {
				return nil, fmt.Errorf("invalid label %d", i)
			}
		}
		off := 80 + 72*i
		binary.NativeEndian.PutUint32(b[off:], uint32(s.Kind))
		copy(b[off+8:off+72], s.Label)
	}
	return b, nil
}

func updateMessage(values []Measurement) []byte {
	b := header(2, uint32(len(values)), 0, 24+8*len(values))
	var mask uint64
	for i, v := range values {
		if v.Valid {
			mask |= uint64(1) << i
			binary.NativeEndian.PutUint64(b[24+i*8:], uint64(v.Value))
		}
	}
	binary.NativeEndian.PutUint64(b[16:], mask)
	return b
}

func send(f *os.File, b []byte) error {
	n, err := f.Write(b)
	if err == nil && n != len(b) {
		return io.ErrShortWrite
	}
	return err
}

// Register creates a uniquely named device. Closing it removes all channels.
func Register(name string, channels []Sensor, expiry time.Duration) (*Device, error) {
	b, err := createMessage(name, channels, expiry)
	if err != nil {
		return nil, err
	}
	f, err := os.OpenFile("/dev/uhwmon", os.O_WRONLY, 0)
	if err != nil {
		return nil, err
	}
	if err = send(f, b); err != nil {
		f.Close()
		return nil, err
	}
	return &Device{file: f, count: len(channels)}, nil
}

// Update publishes a complete snapshot in HWMON units; invalid entries are unavailable.
func (d *Device) Update(values []Measurement) error {
	d.mu.Lock()
	defer d.mu.Unlock()
	if d.file == nil {
		return os.ErrClosed
	}
	if len(values) != d.count {
		return fmt.Errorf("expected %d values", d.count)
	}
	return send(d.file, updateMessage(values))
}

// Close releases the device; it is safe to call more than once.
func (d *Device) Close() error {
	d.mu.Lock()
	defer d.mu.Unlock()
	if d.file == nil {
		return nil
	}
	err := d.file.Close()
	d.file = nil
	return err
}
