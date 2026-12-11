// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

package main

import (
	"errors"
	"fmt"
	"os"
	"runtime"
	"strconv"
	"sync"
	"unsafe"
)

// A raw export (export_grove.py, grove_grow.cpp): the branches as polylines, the twigs as instances of the twig meshes.
type rawTree struct {
	Branches  []rawBranch
	Instances []rawInstance
	Meshes    map[string]*rawMesh
}

type rawBranch struct {
	Parent int
	Dead   bool
	P      []V3
	R      []float64
}

type rawInstance struct {
	O string
	M [4][4]float64
}

type rawMesh struct {
	V    []V3
	Tris []tri
	Mats []string
}

type tri struct {
	ids [3]int
	mat int
}

// The reader: a JSON parser for the raw export's shape alone (a key it does not know is skipped), its large arrays
// parsed on every core - a raw export reaches hundreds of megabytes.
type parser struct {
	b   []byte
	i   int
	err error
}

var errSyntax = errors.New("not a raw export")

func (p *parser) fail() {
	if p.err == nil {
		p.err = fmt.Errorf("%w (byte %d)", errSyntax, p.i)
	}
	p.i = len(p.b)
}

func (p *parser) ws() {
	for p.i < len(p.b) {
		switch p.b[p.i] {
		case ' ', '\t', '\r', '\n':
			p.i++
		default:
			return
		}
	}
}

func (p *parser) peek() byte {
	p.ws()
	if p.i < len(p.b) {
		return p.b[p.i]
	}
	return 0
}

func (p *parser) eat(c byte) bool {
	if p.peek() == c {
		p.i++
		return true
	}
	return false
}

func (p *parser) expect(c byte) {
	if !p.eat(c) {
		p.fail()
	}
}

// A string's bytes as written (escapes kept), and whether it has any.
func (p *parser) rawStr() ([]byte, bool) {
	p.expect('"')
	s, esc := p.i, false
	for p.i < len(p.b) {
		switch p.b[p.i] {
		case '\\':
			esc = true
			p.i += 2
			continue
		case '"':
			p.i++
			return p.b[s : p.i-1], esc
		}
		p.i++
	}
	p.fail()
	return nil, false
}

func (p *parser) str() string {
	s, esc := p.rawStr()
	return p.text(s, esc)
}

func (p *parser) text(s []byte, esc bool) string {
	if !esc {
		return string(s)
	}
	u, err := strconv.Unquote(`"` + string(s) + `"`)
	if err != nil {
		p.fail()
	}
	return u
}

func (p *parser) token() []byte {
	p.ws()
	s := p.i
	for p.i < len(p.b) {
		switch p.b[p.i] {
		case ',', ']', '}', ' ', '\t', '\r', '\n':
			return p.b[s:p.i]
		}
		p.i++
	}
	return p.b[s:p.i]
}

func (p *parser) num() float64 {
	t := p.token()
	if len(t) == 0 {
		p.fail()
		return 0
	}
	f, err := strconv.ParseFloat(unsafe.String(&t[0], len(t)), 64)
	if err != nil {
		p.fail()
	}
	return f
}

func (p *parser) integer() int {
	t := p.token()
	neg := len(t) > 0 && t[0] == '-'
	if neg {
		t = t[1:]
	}
	if len(t) == 0 {
		p.fail()
		return 0
	}
	n := 0
	for _, c := range t {
		if c < '0' || c > '9' {
			p.fail()
			return 0
		}
		n = n*10 + int(c-'0')
	}
	if neg {
		return -n
	}
	return n
}

func (p *parser) boolean() bool {
	switch string(p.token()) {
	case "true":
		return true
	case "false":
		return false
	}
	p.fail()
	return false
}

// Any value, passed over.
func (p *parser) skip() {
	switch p.peek() {
	case '"':
		p.rawStr()
	case '{':
		p.object(func([]byte) { p.skip() })
	case '[':
		p.array(p.skip)
	default:
		p.token()
	}
}

// The fields of the object at the parser, each key as written (a key with an escape is no key of the raw export).
func (p *parser) object(field func(key []byte)) {
	p.expect('{')
	if p.eat('}') {
		return
	}
	for p.err == nil {
		k, _ := p.rawStr()
		p.expect(':')
		field(k)
		if !p.eat(',') {
			p.expect('}')
			return
		}
	}
}

func (p *parser) array(item func()) {
	p.expect('[')
	if p.eat(']') {
		return
	}
	for p.err == nil {
		item()
		if !p.eat(',') {
			p.expect(']')
			return
		}
	}
}

func (p *parser) v3() (v V3) {
	p.expect('[')
	for a := 0; a < 3; a++ {
		if a > 0 {
			p.expect(',')
		}
		v[a] = p.num()
	}
	p.expect(']')
	return v
}

// The items of the array at the parser: where each starts and ends.
func (p *parser) spans() (starts, ends []int) {
	p.expect('[')
	if p.eat(']') {
		return
	}
	depth, s := 0, p.i
	for p.i < len(p.b) && p.err == nil {
		switch p.b[p.i] {
		case '"':
			p.rawStr()
			continue
		case '[', '{':
			depth++
		case ']', '}':
			if depth == 0 {
				starts, ends = append(starts, s), append(ends, p.i)
				p.i++
				return
			}
			depth--
		case ',':
			if depth == 0 {
				starts, ends = append(starts, s), append(ends, p.i)
				s = p.i + 1
			}
		}
		p.i++
	}
	p.fail()
	return
}

// Each item of the array at the parser parsed by a parser of its own, on every core.
func parallelItems[T any](p *parser, parse func(q *parser, out *T)) []T {
	starts, ends := p.spans()
	out := make([]T, len(starts))
	if p.err != nil || len(out) == 0 {
		return out
	}
	chunks := min(runtime.NumCPU()*4, len(out))
	var g group
	var mu sync.Mutex
	for c := 0; c < chunks; c++ {
		lo, hi := c*len(out)/chunks, (c+1)*len(out)/chunks
		g.Go(func() {
			for k := lo; k < hi; k++ {
				q := parser{b: p.b[:ends[k]], i: starts[k]}
				parse(&q, &out[k])
				if q.ws(); q.err == nil && q.i != ends[k] {
					q.fail()
				}
				if q.err != nil {
					mu.Lock()
					if p.err == nil {
						p.err = q.err
					}
					mu.Unlock()
					return
				}
			}
		})
	}
	g.Wait()
	return out
}

func parseBranch(q *parser, b *rawBranch) {
	q.object(func(k []byte) {
		switch string(k) {
		case "parent":
			b.Parent = q.integer()
		case "dead":
			b.Dead = q.boolean()
		case "p":
			q.array(func() { b.P = append(b.P, q.v3()) })
		case "r":
			q.array(func() { b.R = append(b.R, q.num()) })
		default:
			q.skip()
		}
	})
}

func parseInstance(q *parser, in *rawInstance) {
	q.object(func(k []byte) {
		switch string(k) {
		case "o":
			in.O = q.str()
		case "m":
			r := 0
			q.array(func() {
				c := 0
				q.array(func() {
					if r < 4 && c < 4 {
						in.M[r][c] = q.num()
					} else {
						q.fail()
					}
					c++
				})
				r++
			})
		default:
			q.skip()
		}
	})
}

func parseMesh(q *parser) *rawMesh {
	m := &rawMesh{}
	q.object(func(k []byte) {
		switch string(k) {
		case "v":
			q.array(func() { m.V = append(m.V, q.v3()) })
		case "tris":
			q.array(func() {
				var t tri
				f := 0
				q.array(func() {
					switch f {
					case 0:
						x := 0
						q.array(func() {
							if x < 3 {
								t.ids[x] = q.integer()
							} else {
								q.fail()
							}
							x++
						})
					case 2:
						t.mat = q.integer()
					default:
						q.skip()
					}
					f++
				})
				if f < 3 {
					q.fail()
				}
				m.Tris = append(m.Tris, t)
			})
		case "mats":
			q.array(func() { m.Mats = append(m.Mats, q.str()) })
		default:
			q.skip()
		}
	})
	for _, t := range m.Tris {
		for _, id := range t.ids {
			if id < 0 || id >= len(m.V) {
				q.fail()
			}
		}
	}
	return m
}

func loadRaw(path string) (*rawTree, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	t := &rawTree{Meshes: map[string]*rawMesh{}}
	p := &parser{b: data}
	p.object(func(k []byte) {
		switch string(k) {
		case "branches":
			t.Branches = parallelItems(p, parseBranch)
		case "instances":
			t.Instances = parallelItems(p, parseInstance)
		case "meshes":
			p.expect('{')
			if p.eat('}') {
				return
			}
			for p.err == nil {
				name := p.str()
				p.expect(':')
				t.Meshes[name] = parseMesh(p)
				if !p.eat(',') {
					p.expect('}')
					return
				}
			}
		default:
			p.skip()
		}
	})
	if p.err == nil && p.peek() != 0 {
		p.fail()
	}
	if p.err != nil {
		return nil, fmt.Errorf("%s: %w", path, p.err)
	}
	return t, nil
}
