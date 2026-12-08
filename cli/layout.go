package main

import "fmt"

// A key is a HID keyboard usage plus the modifiers held with it.
type key struct{ mod, usage uint8 }

const shift = 0x02 // left shift

const (
	usageBackspace = 0x2a
	usageRight     = 0x4f
)

// Layouts map characters to the keys that produce them on a host set to that
// layout. The dongle only sends key positions; this table is what makes a
// character come out right.
var layouts = map[string]map[rune]key{"us": usLayout()}

func usLayout() map[rune]key {
	m := map[rune]key{}
	for i, c := range "abcdefghijklmnopqrstuvwxyz" {
		m[c] = key{0, uint8(0x04 + i)}
		m[c-'a'+'A'] = key{shift, uint8(0x04 + i)}
	}
	for i, c := range "1234567890" {
		m[c] = key{0, uint8(0x1e + i)}
	}
	for i, c := range "!@#$%^&*()" {
		m[c] = key{shift, uint8(0x1e + i)}
	}
	plain := map[rune]uint8{'\n': 0x28, '\t': 0x2b, ' ': 0x2c, '-': 0x2d, '=': 0x2e, '[': 0x2f, ']': 0x30,
		'\\': 0x31, ';': 0x33, '\'': 0x34, '`': 0x35, ',': 0x36, '.': 0x37, '/': 0x38}
	shifted := map[rune]uint8{'_': 0x2d, '+': 0x2e, '{': 0x2f, '}': 0x30, '|': 0x31, ':': 0x33,
		'"': 0x34, '~': 0x35, '<': 0x36, '>': 0x37, '?': 0x38}
	for c, u := range plain {
		m[c] = key{0, u}
	}
	for c, u := range shifted {
		m[c] = key{shift, u}
	}
	return m
}

// keysFor converts all of text up front, so nothing is typed if any character
// can't be.
func keysFor(text, layout string) ([]key, error) {
	l, ok := layouts[layout]
	if !ok {
		return nil, fmt.Errorf("unknown layout %q", layout)
	}
	keys := make([]key, 0, len(text))
	for i, c := range []rune(text) {
		k, ok := l[c]
		if !ok {
			return nil, fmt.Errorf("character %d has no key in layout %s", i+1, layout) // never echo the text: it is usually a secret
		}
		keys = append(keys, k)
	}
	return keys, nil
}
