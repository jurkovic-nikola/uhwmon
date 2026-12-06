// SPDX-License-Identifier: GPL-2.0-only
package uhwmon

import (
	"encoding/binary"
	"testing"
	"time"
)

func TestCreate(t *testing.T) {
	b, e := createMessage("test_1", []Sensor{{Humidity, "RH"}, {Frequency, "Clock"}}, time.Second)
	if e != nil || len(b) != 224 || binary.NativeEndian.Uint32(b[12:]) != 1000 || binary.NativeEndian.Uint32(b[152:]) != 8 {
		t.Fatalf("bad create %v", e)
	}
}
func TestUpdate(t *testing.T) {
	b := updateMessage([]Measurement{{-123, true}, {99, false}})
	if len(b) != 40 || binary.NativeEndian.Uint64(b[16:]) != 1 || int64(binary.NativeEndian.Uint64(b[24:])) != -123 || binary.NativeEndian.Uint64(b[32:]) != 0 {
		t.Fatal("bad update")
	}
}
func TestInvalid(t *testing.T) {
	for _, n := range []string{"", "bad-name", "a b"} {
		if _, e := createMessage(n, []Sensor{{Temperature, "T"}}, time.Second); e == nil {
			t.Fatal(n)
		}
	}
	if _, e := createMessage("a", []Sensor{{Frequency, "bad\n"}}, time.Second); e == nil {
		t.Fatal("bad label accepted")
	}
}
func TestAllBits(t *testing.T) {
	v := make([]Measurement, 64)
	v[63].Valid = true
	b := updateMessage(v)
	if binary.NativeEndian.Uint64(b[16:]) != uint64(1)<<63 {
		t.Fatal("bit 63")
	}
}
