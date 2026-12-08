package main

import "testing"

func TestKeysForUS(t *testing.T) {
	keys, err := keysFor("aZ!\"\\ ", "us")
	if err != nil {
		t.Fatal(err)
	}
	want := []key{{0, 0x04}, {shift, 0x1d}, {shift, 0x1e}, {shift, 0x34}, {0, 0x31}, {0, 0x2c}}
	for i := range want {
		if keys[i] != want[i] {
			t.Errorf("key %d = %v, want %v", i, keys[i], want[i])
		}
	}
	if _, err := keysFor("é", "us"); err == nil {
		t.Error("é should be rejected in us")
	}
}
