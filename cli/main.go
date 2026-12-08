// hitsu types text through a USB dongle that presents itself as a plain keyboard.
package main

import (
	"flag"
	"fmt"
	"io"
	"math/rand/v2"
	"os"
	"os/exec"
	"os/signal"
	"strconv"
	"strings"
	"time"
)

const usage = `usage:
  hitsu type [-layout us] [-cps 15] [-jitter 0.3] [-hold 45] [-right N] [-backspace N] [-keep-newline] [-pid PID]
               types $HITSU_TYPE if set, else stdin. HITSU_LAYOUT, HITSU_CPS,
               HITSU_JITTER and HITSU_HOLD set defaults; flags override them.
  hitsu led off | idle | solid|blink|breathe|fade COLOR [-period ms] [-brightness 0-100]
  hitsu status
  hitsu abort
  hitsu identity                                   show the USB ID and names it presents
  hitsu identity set VID:PID [-product NAME] [-manufacturer NAME]
  hitsu identity reset                             back to 1209:0001 "USB Keyboard"
  hitsu bootloader                                 reboot into the bootloader for flashing

COLOR is #rrggbb or a name: red green blue white yellow cyan magenta orange purple.`

func main() {
	flag.Usage = func() { fmt.Fprintln(os.Stderr, usage) }
	flag.Parse()
	if flag.NArg() < 1 {
		flag.Usage()
		os.Exit(2)
	}
	d, err := open()
	if err != nil {
		fail(err)
	}
	defer d.close()

	args := flag.Args()
	switch args[0] {
	case "type":
		err = cmdType(d, args[1:])
	case "led":
		err = cmdLED(d, args[1:])
	case "status":
		var s status
		if s, err = d.status(); err == nil {
			fmt.Printf("firmware %d, queue free %d, queued %d, host LEDs %#02x\n", s.Version, s.Free, s.Queued, s.HostLEDs)
		}
	case "abort":
		err = d.abort()
	case "bootloader":
		err = d.bootloader()
	case "identity":
		err = cmdIdentity(d, args[1:])
	default:
		flag.Usage()
		os.Exit(2)
	}
	if err != nil {
		fail(err)
	}
}

func fail(err error) {
	fmt.Fprintln(os.Stderr, "hitsu:", err)
	os.Exit(1)
}

func cmdType(d *device, args []string) error {
	fs := flag.NewFlagSet("type", flag.ExitOnError)
	layout := fs.String("layout", envOr("HITSU_LAYOUT", "us"), "keyboard layout the target host uses")
	cps := fs.Float64("cps", envNum("HITSU_CPS", 15), "mean characters per second")
	jitter := fs.Float64("jitter", envNum("HITSU_JITTER", 0.3), "random spread of key timing, as a fraction")
	hold := fs.Float64("hold", envNum("HITSU_HOLD", 45), "mean ms each key is held")
	right := fs.Int("right", 0, "press Right arrow this many times first (to reach the end of a typed trigger)")
	backspace := fs.Int("backspace", 0, "then press Backspace this many times (to erase it)")
	keepNL := fs.Bool("keep-newline", false, "type a trailing newline instead of dropping it")
	pid := fs.Int("pid", 0, "only type while the app with this pid is frontmost: wait up to 30 s for it, stop if it loses focus")
	fs.Parse(args)
	if *cps <= 0 {
		return fmt.Errorf("type: cps must be positive")
	}

	var text string
	if v, ok := os.LookupEnv("HITSU_TYPE"); ok {
		text = v
	} else {
		in, err := io.ReadAll(os.Stdin)
		if err != nil {
			return err
		}
		text = string(in)
	}
	if !*keepNL {
		text = strings.TrimSuffix(strings.TrimSuffix(text, "\n"), "\r")
	}
	keys, err := keysFor(text, *layout)
	if err != nil {
		return err
	}

	// Release everything if interrupted mid-way.
	sig := make(chan os.Signal, 1)
	signal.Notify(sig, os.Interrupt)
	go func() { <-sig; d.abort(); os.Exit(130) }()

	interval := 1000 / *cps
	events := make([]byte, 0, (len(keys)+max(*right, 0)+max(*backspace, 0))*4)
	// Erasing a trigger is a machine's job, not typing: back to back, one USB poll each way.
	// Taps rather than a held key, so the count is exact whatever the host's key repeat.
	for range max(*right, 0) {
		events = append(events, 0, usageRight, 1, 0)
	}
	for range max(*backspace, 0) {
		events = append(events, 0, usageBackspace, 1, 0)
	}
	for _, k := range keys {
		h := clamp(*hold*spread(*jitter), 15, 120)
		g := clamp(interval*spread(*jitter)-h, 5, 255)
		events = append(events, k.mod, k.usage, byte(h), byte(g))
	}

	ahead := 60 // events queued at once; 60 stays under V-USB's 254-byte transfer limit
	trace("keys ready: %d to type, %d erase", len(keys), max(*right, 0)+max(*backspace, 0))
	if *pid != 0 {
		trace("waiting for the target app (pid %d) to be in front; now %d", *pid, frontPID())
		if err := waitFront(d, *pid, 30*time.Second); err != nil {
			return err
		}
		trace("target app in front")
		ahead = 3 // keep the queue short so a focus change stops typing within a few keys
	}
	trace("typing")
	defer trace("done")

	for len(events) > 0 {
		if *pid != 0 && frontPID() != *pid {
			d.abort()
			return fmt.Errorf("type: stopped, the target app lost focus")
		}
		s, err := d.status()
		if err != nil {
			return err
		}
		n := min(int(s.Free)-(39-ahead), len(events)/4, ahead) * 4 // 39 = the firmware's queue size
		if n < 0 {
			n = 0
		}
		if n == 0 {
			time.Sleep(50 * time.Millisecond)
			continue
		}
		if err := d.queue(events[:n]); err != nil {
			return err
		}
		events = events[n:]
	}
	for { // wait for the last key so the caller knows typing is done
		if *pid != 0 && frontPID() != *pid {
			d.abort()
			return fmt.Errorf("type: stopped, the target app lost focus")
		}
		s, err := d.status()
		if err != nil || s.Queued == 0 {
			return err
		}
		time.Sleep(20 * time.Millisecond)
	}
}

// trace prints a timestamped phase to stderr when HITSU_DEBUG is set (never the text typed).
func trace(f string, a ...any) {
	if os.Getenv("HITSU_DEBUG") != "" {
		fmt.Fprintf(os.Stderr, "hitsu: %s "+f+"\n", append([]any{time.Now().Format("15:04:05.000")}, a...)...)
	}
}

// frontPID is the pid of the frontmost app, or 0 if it can't be read.
func frontPID() int {
	asn, err := exec.Command("lsappinfo", "front").Output()
	if err != nil {
		return 0
	}
	out, err := exec.Command("lsappinfo", "info", "-only", "pid", strings.TrimSpace(string(asn))).Output()
	if err != nil {
		return 0
	}
	_, v, _ := strings.Cut(strings.TrimSpace(string(out)), "=")
	n, _ := strconv.Atoi(v)
	return n
}

// waitFront waits for the target app to be frontmost, blinking the LED yellow
// to ask for it, so a secret that took a while to unlock never lands elsewhere.
func waitFront(d *device, pid int, limit time.Duration) error {
	if frontPID() == pid {
		return nil
	}
	d.led(2, 255, 160, 0, 400)
	defer d.led(3, 255, 96, 0, 800)
	for end := time.Now().Add(limit); time.Now().Before(end); time.Sleep(100 * time.Millisecond) {
		if frontPID() == pid {
			return nil
		}
	}
	return fmt.Errorf("type: the target app did not come back to the front within %s; nothing typed", limit)
}

func envOr(name, def string) string {
	if v := os.Getenv(name); v != "" {
		return v
	}
	return def
}

func envNum(name string, def float64) float64 {
	v := os.Getenv(name)
	if v == "" {
		return def
	}
	f, err := strconv.ParseFloat(v, 64)
	if err != nil {
		fail(fmt.Errorf("%s: not a number", name))
	}
	return f
}

// spread returns a factor around 1 with the given relative spread.
func spread(j float64) float64 { return 1 + j*(rand.Float64()*2-1) }

func clamp(x, lo, hi float64) float64 { return max(lo, min(hi, x)) }

var ledModes = map[string]uint8{"off": 0, "solid": 1, "blink": 2, "breathe": 3, "fade": 4, "idle": 5}

var colours = map[string]uint32{"red": 0xff0000, "green": 0x00ff00, "blue": 0x0000ff, "white": 0xffffff,
	"yellow": 0xffff00, "cyan": 0x00ffff, "magenta": 0xff00ff, "orange": 0xff6000, "purple": 0x8000ff}

func cmdLED(d *device, args []string) error {
	if len(args) < 1 {
		return fmt.Errorf("led: need a mode")
	}
	mode, ok := ledModes[args[0]]
	if !ok {
		return fmt.Errorf("led: unknown mode %q", args[0])
	}
	if mode == 0 || mode == 5 {
		return d.led(mode, 0, 0, 0, 0)
	}
	if len(args) < 2 {
		return fmt.Errorf("led: need a colour")
	}
	rgb, ok := colours[args[1]]
	if !ok {
		c, err := strconv.ParseUint(strings.TrimPrefix(args[1], "#"), 16, 32)
		if err != nil || len(strings.TrimPrefix(args[1], "#")) != 6 {
			return fmt.Errorf("led: bad colour %q", args[1])
		}
		rgb = uint32(c)
	}
	fs := flag.NewFlagSet("led", flag.ExitOnError)
	period := fs.Uint("period", 1000, "ms per blink/breathe cycle, or fade duration")
	bright := fs.Float64("brightness", 100, "percent")
	fs.Parse(args[2:])

	// The eye is roughly logarithmic: square the brightness so 50% looks like half.
	scale := func(c uint32) uint8 {
		b := clamp(*bright, 0, 100) / 100
		return uint8(float64(c) * b * b)
	}
	return d.led(mode, scale(rgb>>16&0xff), scale(rgb>>8&0xff), scale(rgb&0xff), uint16(min(*period, 65535)))
}

func cmdIdentity(d *device, args []string) error {
	if len(args) == 0 {
		vid, pid, mfr, product := d.identity()
		fmt.Printf("%04x:%04x  manufacturer %q  product %q\n", uint16(vid), uint16(pid), mfr, product)
		return nil
	}
	switch args[0] {
	case "reset":
		return d.setIdentity(nil)
	case "set":
	default:
		return fmt.Errorf("identity: unknown %q", args[0])
	}
	if len(args) < 2 {
		return fmt.Errorf("identity set: need VID:PID")
	}
	var vid, pid uint16
	if _, err := fmt.Sscanf(args[1], "%04x:%04x", &vid, &pid); err != nil {
		return fmt.Errorf("identity set: bad VID:PID %q", args[1])
	}
	fs := flag.NewFlagSet("identity", flag.ExitOnError)
	product := fs.String("product", "USB Keyboard", "product name; empty for none")
	mfr := fs.String("manufacturer", "", "manufacturer name; empty for none")
	fs.Parse(args[2:])
	for _, s := range []string{*product, *mfr} {
		if len(s) > 24 {
			return fmt.Errorf("identity set: names are at most 24 characters")
		}
		for _, c := range s {
			if c < 0x20 || c > 0x7e {
				return fmt.Errorf("identity set: names must be printable ASCII")
			}
		}
	}
	p := []byte{byte(vid), byte(vid >> 8), byte(pid), byte(pid >> 8), byte(len(*product))}
	p = append(p, *product...)
	p = append(p, byte(len(*mfr)))
	p = append(p, *mfr...)
	return d.setIdentity(p)
}
