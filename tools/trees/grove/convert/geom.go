// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

package main

import (
	"math"
	"runtime"
	"sort"
	"sync"
)

type V3 [3]float64

func (a V3) add(b V3) V3      { return V3{a[0] + b[0], a[1] + b[1], a[2] + b[2]} }
func (a V3) sub(b V3) V3      { return V3{a[0] - b[0], a[1] - b[1], a[2] - b[2]} }
func (a V3) mul(s float64) V3 { return V3{a[0] * s, a[1] * s, a[2] * s} }
func (a V3) neg() V3          { return V3{-a[0], -a[1], -a[2]} }
func (a V3) dot(b V3) float64 { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2] }
func (a V3) norm() float64    { return math.Sqrt(a.dot(a)) }
func (a V3) div(s float64) V3 { return V3{a[0] / s, a[1] / s, a[2] / s} }
func (a V3) cross(b V3) V3 {
	return V3{a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]}
}

var yAxis = V3{0, 1, 0}

func unit(v, fallback V3) V3 {
	if n := v.norm(); n > 1e-12 {
		return v.div(n)
	}
	return fallback
}

// Blender's axes (z up) as the engine's (y up).
func toEngine(p V3) V3 { return V3{p[0], p[2], p[1]} }

// An affine 4x4 row-major transform applied to a point, and its 3x3 part to a direction.
func xform(m *[4][4]float64, p V3) V3 {
	return V3{m[0][0]*p[0] + m[0][1]*p[1] + m[0][2]*p[2] + m[0][3],
		m[1][0]*p[0] + m[1][1]*p[1] + m[1][2]*p[2] + m[1][3],
		m[2][0]*p[0] + m[2][1]*p[1] + m[2][2]*p[2] + m[2][3]}
}

func xdir(m *[4][4]float64, p V3) V3 {
	return V3{m[0][0]*p[0] + m[0][1]*p[1] + m[0][2]*p[2],
		m[1][0]*p[0] + m[1][1]*p[1] + m[1][2]*p[2],
		m[2][0]*p[0] + m[2][1]*p[1] + m[2][2]*p[2]}
}

func clamp(x, lo, hi float64) float64 { return math.Min(math.Max(x, lo), hi) }

func arclen(p []V3) []float64 {
	s := make([]float64, len(p))
	for i := 1; i < len(p); i++ {
		s[i] = s[i-1] + p[i].sub(p[i-1]).norm()
	}
	return s
}

// The points a polyline keeps (indices, ascending): Ramer-Douglas-Peucker, the tolerance a share of the local radius;
// the radius off its straight line counts as a bend.
func rdp(p []V3, r []float64, tolK, tolMin float64) []int {
	keep := make([]bool, len(p))
	keep[0], keep[len(p)-1] = true, true
	stack := [][2]int{{0, len(p) - 1}}
	for len(stack) > 0 {
		ab := stack[len(stack)-1]
		stack = stack[:len(stack)-1]
		a, b := ab[0], ab[1]
		if b <= a+1 {
			continue
		}
		d := p[b].sub(p[a])
		l2 := math.Max(d.dot(d), 1e-12)
		best, at := math.Inf(-1), -1
		for i := a + 1; i < b; i++ {
			t := clamp(p[i].sub(p[a]).dot(d)/l2, 0, 1)
			dist := p[i].sub(p[a].add(d.mul(t))).norm()
			dr := math.Abs(r[i] - (r[a] + t*(r[b]-r[a])))
			e := math.Max(dist, dr) - math.Max(tolK*r[i], tolMin)
			if e > best {
				best, at = e, i
			}
		}
		if best > 0 {
			keep[at] = true
			stack = append(stack, [2]int{a, at}, [2]int{at, b})
		}
	}
	out := []int{}
	for i, k := range keep {
		if k {
			out = append(out, i)
		}
	}
	return out
}

// The arclength along polyline p of the point nearest q, and the distance.
func project(p []V3, q V3) (float64, float64) {
	bestD, bestK, bestT := math.Inf(1), 0, 0.0
	for k := 0; k+1 < len(p); k++ {
		ab := p[k+1].sub(p[k])
		t := clamp(q.sub(p[k]).dot(ab)/math.Max(ab.dot(ab), 1e-12), 0, 1)
		d := p[k].add(ab.mul(t)).sub(q).norm()
		if d < bestD {
			bestD, bestK, bestT = d, k, t
		}
	}
	s := arclen(p)
	return s[bestK] + bestT*p[bestK+1].sub(p[bestK]).norm(), bestD
}

// numpy.interp: xp increasing, the ends held past them.
func interp(x float64, xp, fp []float64) float64 {
	n := len(xp)
	if n == 1 || x < xp[0] {
		return fp[0]
	}
	if x >= xp[n-1] {
		return fp[n-1]
	}
	j := sort.Search(n, func(i int) bool { return xp[i] > x }) - 1
	slope := (fp[j+1] - fp[j]) / (xp[j+1] - xp[j])
	v := slope*(x-xp[j]) + fp[j]
	if math.IsNaN(v) {
		v = slope*(x-xp[j+1]) + fp[j+1]
		if math.IsNaN(v) && fp[j] == fp[j+1] {
			v = fp[j]
		}
	}
	return v
}

func interpV3(x float64, s []float64, c []V3) V3 {
	var out V3
	col := make([]float64, len(c))
	for a := 0; a < 3; a++ {
		for i := range c {
			col[i] = c[i][a]
		}
		out[a] = interp(x, s, col)
	}
	return out
}

func linspace(stop float64, n int) []float64 {
	out := make([]float64, n)
	if n == 1 {
		return out
	}
	step := stop / float64(n-1)
	for i := 0; i < n-1; i++ {
		out[i] = float64(i) * step
	}
	out[n-1] = stop
	return out
}

func median(v []float64) float64 {
	s := append([]float64(nil), v...)
	sort.Float64s(s)
	n := len(s)
	if n%2 == 1 {
		return s[n/2]
	}
	return (s[n/2-1] + s[n/2]) / 2
}

// numpy.quantile's linear method over sorted values.
func quantileSorted(s []float64, q float64) float64 {
	idx := q * float64(len(s)-1)
	lo := int(math.Floor(idx))
	if lo >= len(s)-1 {
		return s[len(s)-1]
	}
	a, b, t := s[lo], s[lo+1], idx-float64(lo)
	if t >= 0.5 {
		return b - (b-a)*(1-t)
	}
	return a + (b-a)*t
}

// numpy's pairwise sum of a float64 array (its add.reduce over a contiguous axis).
func pairwiseSum(a []float64) float64 {
	n := len(a)
	if n < 8 {
		res := 0.0
		for _, x := range a {
			res += x
		}
		return res
	}
	if n <= 128 {
		var r [8]float64
		copy(r[:], a[:8])
		i := 8
		for ; i < n-n%8; i += 8 {
			for j := 0; j < 8; j++ {
				r[j] += a[i+j]
			}
		}
		res := ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]))
		for ; i < n; i++ {
			res += a[i]
		}
		return res
	}
	n2 := n / 2
	n2 -= n2 % 8
	return pairwiseSum(a[:n2]) + pairwiseSum(a[n2:])
}

// A Morton code of a non-negative integer point (21 bits an axis).
func morton(q [3]uint64) uint64 {
	var out uint64
	for b := 0; b < 21; b++ {
		for x := 0; x < 3; x++ {
			out |= ((q[x] >> uint(b)) & 1) << uint(3*b+x)
		}
	}
	return out
}

// The symmetric 3x3 eigensystem (cyclic Jacobi): the values falling, each vector a unit row.
func eigSym3(a [3][3]float64) ([3]float64, [3]V3) {
	v := [3][3]float64{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}
	for sweep := 0; sweep < 64; sweep++ {
		off := a[0][1]*a[0][1] + a[0][2]*a[0][2] + a[1][2]*a[1][2]
		if off < 1e-30*(a[0][0]*a[0][0]+a[1][1]*a[1][1]+a[2][2]*a[2][2])+1e-300 {
			break
		}
		for p := 0; p < 2; p++ {
			for q := p + 1; q < 3; q++ {
				if a[p][q] == 0 {
					continue
				}
				theta := (a[q][q] - a[p][p]) / (2 * a[p][q])
				t := 1 / (math.Abs(theta) + math.Sqrt(theta*theta+1))
				if theta < 0 {
					t = -t
				}
				c := 1 / math.Sqrt(t*t+1)
				s := t * c
				for k := 0; k < 3; k++ {
					akp, akq := a[k][p], a[k][q]
					a[k][p], a[k][q] = c*akp-s*akq, s*akp+c*akq
				}
				for k := 0; k < 3; k++ {
					apk, aqk := a[p][k], a[q][k]
					a[p][k], a[q][k] = c*apk-s*aqk, s*apk+c*aqk
				}
				for k := 0; k < 3; k++ {
					vkp, vkq := v[k][p], v[k][q]
					v[k][p], v[k][q] = c*vkp-s*vkq, s*vkp+c*vkq
				}
			}
		}
	}
	order := []int{0, 1, 2}
	sort.SliceStable(order, func(i, j int) bool { return a[order[i]][order[i]] > a[order[j]][order[j]] })
	var vals [3]float64
	var vecs [3]V3
	for i, k := range order {
		vals[i] = a[k][k]
		vecs[i] = unit(V3{v[0][k], v[1][k], v[2][k]}, yAxis)
	}
	return vals, vecs
}

// The principal axes of points (numpy's SVD of the centred points): the mean, the singular values and the right
// singular vectors as rows, and how many rows numpy would give (at most the points).
func pca(p []V3) (V3, [3]float64, [3]V3, int) {
	var c V3
	for _, q := range p {
		c = c.add(q)
	}
	c = c.div(float64(len(p)))
	var m [3][3]float64
	for _, q := range p {
		d := q.sub(c)
		for i := 0; i < 3; i++ {
			for j := 0; j < 3; j++ {
				m[i][j] += d[i] * d[j]
			}
		}
	}
	vals, vecs := eigSym3(m)
	var sv [3]float64
	for i := range vals {
		sv[i] = math.Sqrt(math.Max(vals[i], 0))
	}
	return c, sv, vecs, min(len(p), 3)
}

// A static 3D tree for the nearest point of a set (the distance and the point's index; of equal distances the lower
// index).
type kdTree struct {
	pts   []V3
	idx   []int
	lp    []V3
	nodes []kdNode
}

type kdNode struct {
	lo, hi, axis, left, right int
	split                     float64
}

func newKD(pts []V3) *kdTree {
	t := &kdTree{pts: pts, idx: make([]int, len(pts))}
	for i := range t.idx {
		t.idx[i] = i
	}
	if len(pts) > 0 {
		t.nodes = t.build(0, len(pts), make([]kdNode, 0, 2*len(pts)/kdLeaf+2))
	}
	t.lp = make([]V3, len(pts))
	for k, i := range t.idx {
		t.lp[k] = pts[i]
	}
	return t
}

// The most points a leaf of the tree holds, and the fewest a range has for its halves to be built at once.
const (
	kdLeaf     = 12
	kdParallel = 1 << 15
)

// Puts the k-th smallest of idx[lo:hi] by the axis at k, the smaller ones before it and the larger after it.
func (t *kdTree) selectK(lo, hi, k, axis int) {
	idx, pts := t.idx, t.pts
	key := func(i int) float64 { return pts[idx[i]][axis] }
	for hi-lo > 1 {
		// (The median of three as the pivot, moved to the end.)
		m := lo + (hi-lo)/2
		if key(m) < key(lo) {
			idx[m], idx[lo] = idx[lo], idx[m]
		}
		if key(hi-1) < key(lo) {
			idx[hi-1], idx[lo] = idx[lo], idx[hi-1]
		}
		if key(m) < key(hi-1) {
			idx[m], idx[hi-1] = idx[hi-1], idx[m]
		}
		pv := key(hi - 1)
		// (Three ways: smaller, equal, larger.)
		lt, i, gt := lo, lo, hi-1
		for i < gt {
			switch v := key(i); {
			case v < pv:
				idx[lt], idx[i] = idx[i], idx[lt]
				lt++
				i++
			case v > pv:
				gt--
				idx[gt], idx[i] = idx[i], idx[gt]
			default:
				i++
			}
		}
		idx[gt], idx[hi-1] = idx[hi-1], idx[gt]
		gt++
		switch {
		case k < lt:
			hi = lt
		case k >= gt:
			lo = gt
		default:
			return
		}
	}
}

// Builds idx[lo:hi] onto nodes, its root first and then each half's nodes in turn, the halves of a large range at
// once: the nodes and their order are the same as one thread's.
func (t *kdTree) build(lo, hi int, nodes []kdNode) []kdNode {
	id := len(nodes)
	nodes = append(nodes, kdNode{lo: lo, hi: hi, left: -1, right: -1})
	if hi-lo <= kdLeaf {
		return nodes
	}
	mn := V3{math.Inf(1), math.Inf(1), math.Inf(1)}
	mx := V3{math.Inf(-1), math.Inf(-1), math.Inf(-1)}
	for _, i := range t.idx[lo:hi] {
		p := &t.pts[i]
		for a := 0; a < 3; a++ {
			mn[a] = math.Min(mn[a], p[a])
			mx[a] = math.Max(mx[a], p[a])
		}
	}
	axis := 0
	for a := 1; a < 3; a++ {
		if mx[a]-mn[a] > mx[axis]-mn[axis] {
			axis = a
		}
	}
	mid := lo + (hi-lo)/2
	t.selectK(lo, hi, mid, axis)
	nodes[id].axis = axis
	nodes[id].split = t.pts[t.idx[mid]][axis]
	nodes[id].left = len(nodes)
	if hi-lo < kdParallel {
		nodes = t.build(lo, mid, nodes)
		nodes[id].right = len(nodes)
		return t.build(mid, hi, nodes)
	}
	var right []kdNode
	var g group
	g.Go(func() { right = t.build(mid, hi, nil) })
	nodes = t.build(lo, mid, nodes)
	g.Wait()
	at := len(nodes)
	nodes[id].right = at
	for _, n := range right {
		if n.left >= 0 {
			n.left += at
			n.right += at
		}
		nodes = append(nodes, n)
	}
	return nodes
}

// Runs f over [0, n) in a few ranges at once, one per processor.
func parallelRange(n int, f func(lo, hi int)) {
	parts := min(runtime.GOMAXPROCS(0), max(n/1024, 1))
	var g group
	for p := 0; p < parts; p++ {
		lo, hi := n*p/parts, n*(p+1)/parts
		g.Go(func() { f(lo, hi) })
	}
	g.Wait()
}

// group runs functions on goroutines and hands the first panic of one to whoever waits for them, so that the job's
// own recovery turns it into the job's error instead of the end of every conversion.
type group struct {
	wg     sync.WaitGroup
	mu     sync.Mutex
	caught any
}

func (g *group) Go(f func()) {
	g.wg.Add(1)
	go func() {
		defer g.wg.Done()
		defer func() {
			if p := recover(); p != nil {
				g.mu.Lock()
				if g.caught == nil {
					g.caught = p
				}
				g.mu.Unlock()
			}
		}()
		f()
	}()
}

func (g *group) Wait() {
	g.wg.Wait()
	if g.caught != nil {
		panic(g.caught)
	}
}

// The nearest point to q and its distance; of equal distances the lowest index.
func (t *kdTree) nearest(q V3) (float64, int) {
	if len(t.pts) == 0 {
		return math.Inf(1), -1
	}
	type visit struct {
		n     int
		bound float64
	}
	var stack [96]visit
	sp := 1
	stack[0] = visit{0, 0}
	best, bi := math.Inf(1), -1
	for sp > 0 {
		sp--
		v := stack[sp]
		if v.bound > best {
			continue
		}
		nd := &t.nodes[v.n]
		for nd.left >= 0 {
			diff := q[nd.axis] - nd.split
			near, far := nd.left, nd.right
			if diff >= 0 {
				near, far = nd.right, nd.left
			}
			stack[sp] = visit{far, diff * diff}
			sp++
			nd = &t.nodes[near]
		}
		for k := nd.lo; k < nd.hi; k++ {
			d := t.lp[k].sub(q)
			d2 := d.dot(d)
			if i := t.idx[k]; d2 < best || (d2 == best && i < bi) {
				best, bi = d2, i
			}
		}
	}
	return math.Sqrt(best), bi
}

// The surface roots' random numbers: splitmix64, the same stream on every machine.
type rng struct{ s uint64 }

func (r *rng) next() uint64 {
	r.s += 0x9E3779B97F4A7C15
	z := r.s
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9
	z = (z ^ (z >> 27)) * 0x94D049BB133111EB
	return z ^ (z >> 31)
}

func (r *rng) random() float64 { return float64(r.next()>>11) * (1.0 / 9007199254740992.0) }

func (r *rng) integers(lo, hi int) int { return lo + int(r.random()*float64(hi-lo)) }

func (r *rng) normal(mu, sd float64) float64 {
	u1 := 1.0 - r.random()
	u2 := r.random()
	return mu + sd*math.Sqrt(-2.0*math.Log(u1))*math.Cos(2.0*math.Pi*u2)
}
