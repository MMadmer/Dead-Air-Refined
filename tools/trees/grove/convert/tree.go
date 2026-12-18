// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

package main

import (
	"bytes"
	"container/heap"
	"encoding/binary"
	"errors"
	"fmt"
	"hash/crc32"
	"math"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"sync"
)

const (
	// The base radii (m) from which a branch is the engine's level 1 (a limb) and level 2 (a branch); thinner ones are 3.
	levelR1, levelR2 = 0.04, 0.012
	// A branch whose last radius is this (m) or more ends in a rounded end, not an open tube.
	nubR = 0.0035
	// The kept wood's sample spacing (m) for finding the branch a leaf grows on.
	sampleStep = 0.02
	// The thinnest trunk (m, its radius at breast height) given surface roots; the depth (m) the trunk goes on into the
	// ground past its foot (a tree on a slope keeps its downhill side in the ground).
	rootMinR, sink = 0.025, 0.3
	// An axis's flag: dead wood, a root (tools/trees/FORMAT.md).
	deadFlag, rootFlag = 1, 2
	// The focal length (px a metre at a metre: 1080 rows, 70 degrees) the wood's budget is measured with.
	focal = 771.0
	// The simplification of a branch (rdp): a share of the local radius, and at least that (m) and a share of the
	// branch's length; the trunk's own.
	tolK, tolMin, tolLen   = 1.0, 0.01, 0.02
	trunkTolK, trunkTolMin = 0.5, 0.008
	// A twig whose foot is this near the kept wood grows on it (m): its branch was kept.
	twigOn = 0.03
	// The largest a leaf grows to keep the area (m; the file's leaves are under a metre).
	leafSize = 0.99
	// The step (m) the branches are sampled at to find the one each twig grows on.
	carryStep = 0.05
)

// The viewer the wood's budget is measured for: metres off the trunk's foot, sideways and up.
var eyeOffset = V3{2.0, 1.7, 0.0}

// The triangles of an axis drawn for a viewer at eye (da_trees.cpp view: 32 sides from 26 px, 16 from 6.57, 8 from
// 1.5, else the far wood's five; the branches 16 at the most from 2.62 px, the twigs 8; the depth 1.5 m at the least).
func drawnTris(c []V3, r []float64, level int, eye V3) int {
	sides := 0
	for i := 0; i+1 < len(c); i++ {
		d := math.Max(c[i].add(c[i+1]).mul(0.5).sub(eye).norm(), 1.5)
		px := math.Min(r[i], r[i+1]) * focal / d
		switch {
		case level <= 1:
			switch {
			case px >= 26.0:
				sides += 32
			case px >= 6.57:
				sides += 16
			case px >= 1.5:
				sides += 8
			default:
				sides += 5
			}
		case level == 2:
			switch {
			case px >= 2.62:
				sides += 16
			case px >= 1.5:
				sides += 8
			default:
				sides += 5
			}
		default:
			if px >= 1.5 {
				sides += 8
			} else {
				sides += 5
			}
		}
	}
	return sides * 2
}

func column(c []V3, a int) []float64 {
	out := make([]float64, len(c))
	for i := range c {
		out[i] = c[i][a]
	}
	return out
}

// A trunk's radius at breast height (1.3 m over its foot, a tenth of a smaller tree's height).
func breastRadius(c []V3, r []float64) float64 {
	y := make([]float64, len(c))
	ymax := math.Inf(-1)
	for i := range c {
		y[i] = c[i][1] - c[0][1]
		ymax = math.Max(ymax, y[i])
	}
	h := 1.3
	if ymax < 13.0 {
		h = math.Min(1.3, 0.1*ymax)
	}
	return interp(h, y, r)
}

// A grown tree's wood brought to the species' measured proportions: The Grove's trunk is as thick as its tips make it
// (the more tips, the thicker; a tree grown alone carries many more than one grown in a stand), and its limbs are thinner
// against the trunk than the laser scans of real trees show. Every radius is scaled by a factor that runs, on a
// logarithmic scale of the radius, from one at the living tips' median radius (the tips keep their grown size) through
// the limbs' factor at the median base of the first-order branches a metre long or more (their base diameter limb times
// the trunk's at breast height; 0: none) to the trunk's at its breast height (its diameter ratio times the tree's height
// at the most; 0: never thinned), held beyond either end. The limbs' factor is kept where a thicker radius still comes out
// thicker. The trunk's and the limbs' factors are returned.
func slenderize(br []rawBranch, ratio, limb float64) (float64, float64) {
	c := make([]V3, len(br[0].P))
	for k, p := range br[0].P {
		c[k] = toEngine(p)
	}
	top := math.Inf(-1)
	var tips, bases []float64
	for _, b := range br {
		for _, p := range b.P {
			top = math.Max(top, toEngine(p)[1])
		}
		if b.Dead || len(b.R) == 0 {
			continue
		}
		tips = append(tips, b.R[len(b.R)-1])
		if b.Parent == 0 {
			if s := arclen(b.P); s[len(s)-1] >= 1.0 {
				bases = append(bases, b.R[0])
			}
		}
	}
	rb := breastRadius(c, br[0].R)
	thin := 1.0
	if ratio > 0 && rb > 0 {
		thin = math.Min(1, ratio*(top-c[0][1])/(2*rb))
	}
	r0 := math.Max(median(tips), 1e-4)
	if rb <= r0 {
		return 1, 1
	}
	// The anchors: (the radius's logarithm over the tips', the factor's logarithm).
	xs, ys := []float64{0}, []float64{0}
	kl := 1.0
	if rl := median(bases); limb > 0 && len(bases) > 0 && rl > r0 && rl < rb {
		kl = math.Min(clamp(limb*rb*thin/rl, 0.5, 3), thin*math.Pow(rb/rl, 0.8))
		xs, ys = append(xs, math.Log(rl/r0)), append(ys, math.Log(kl))
	}
	if thin >= 1 && kl == 1 {
		return 1, 1
	}
	xs, ys = append(xs, math.Log(rb/r0)), append(ys, math.Log(thin))
	for i := range br {
		for k, r := range br[i].R {
			br[i].R[k] = r * math.Exp(interp(clamp(math.Log(r/r0), 0, xs[len(xs)-1]), xs, ys))
		}
	}
	return thin, kl
}

// A trunk with its root flare: points put into its line where the flare is (the line itself unchanged), every radius
// under the flare's top widened toward the foot, and a point sink below the foot.
func flared(c []V3, r []float64, flare float64) ([]V3, []float64) {
	rb := breastRadius(c, r)
	top := math.Max(2.5*rb, 0.25)
	s := arclen(c)
	s2 := append([]float64(nil), s...)
	for _, t := range []float64{0.06, 0.15, 0.3, 0.5, 0.75, 1.0} {
		if t*top < s[len(s)-1] {
			s2 = append(s2, t*top)
		}
	}
	sort.Float64s(s2)
	u := s2[:0:0]
	for i, x := range s2 {
		if i == 0 || x != s2[i-1] {
			u = append(u, x)
		}
	}
	s2 = u
	cols := [3][]float64{column(c, 0), column(c, 1), column(c, 2)}
	c2 := make([]V3, len(s2)+1)
	r2 := make([]float64, len(s2)+1)
	for i, x := range s2 {
		for a := 0; a < 3; a++ {
			c2[i+1][a] = interp(x, s, cols[a])
		}
		r2[i+1] = interp(x, s, r) * (1.0 + flare*math.Exp(-2.8*x/top))
	}
	c2[0] = c2[1].sub(V3{0, sink, 0})
	r2[0] = r2[1]
	return c2, r2
}

type rootLine struct {
	p []V3
	r []float64
}

// The surface roots round a trunk's foot (engine space): each a line of points and radii, its first point on the
// trunk's line where it leaves it.
func surfaceRoots(trunk []V3, rb float64, g *rng, count int, reach float64) []rootLine {
	var out []rootLine
	if rb < rootMinR || count <= 0 {
		return out
	}
	n := max(count+g.integers(-1, 2), 3)
	a0 := g.random() * 2.0 * math.Pi
	ty := column(trunk, 1)
	cols := [3][]float64{column(trunk, 0), ty, column(trunk, 2)}
	for j := 0; j < n; j++ {
		ang := a0 + 2.0*math.Pi*float64(j)/float64(n) + g.normal(0.0, 0.22)
		d := V3{math.Cos(ang), 0, math.Sin(ang)}
		side := V3{-d[2], 0, d[0]}
		L := rb * reach * (0.6 + 0.8*g.random())
		r0 := rb * (0.3 + 0.2*g.random())
		yf := r0
		var foot V3
		for a := 0; a < 3; a++ {
			foot[a] = interp(trunk[0][1]+sink+yf, ty, cols[a])
		}
		foot[1] = trunk[0][1] + sink + yf
		wig, ph := L*(0.04+0.05*g.random()), g.random()*2.0*math.Pi
		var rl rootLine
		for _, t := range []float64{0.0, 0.12, 0.25, 0.42, 0.6, 0.8, 1.0} {
			rt := r0 * (1.0 - 0.75*math.Pow(t, 0.8))
			// (Its top over the ground for two thirds of its length, under it by its whole thickness at its end.)
			y := yf*math.Pow(1.0-t, 2) + 0.35*rt - math.Pow(t, 3)*(r0+0.12*L)
			q := foot.add(d.mul(t * L)).add(side.mul(wig * math.Sin(ph+5.0*t) * t))
			q[1] = foot[1] - yf + y
			rl.p = append(rl.p, q)
			rl.r = append(rl.r, math.Max(rt, 0.0015))
		}
		out = append(out, rl)
	}
	return out
}

// A branch that ends thick closed by a rounded end of bark: a quarter circle of points past its last one.
func roundedEnd(c []V3, r []float64) ([]V3, []float64) {
	n := len(c)
	if r[n-1] < nubR || n < 2 {
		return c, r
	}
	d := unit(c[n-1].sub(c[n-2]), yAxis)
	ce := append(make([]V3, 0, n+3), c...)
	re := append(make([]float64, 0, n+3), r...)
	for _, t := range []float64{0.5, 0.8, 0.95} {
		ce = append(ce, c[n-1].add(d.mul(r[n-1]*t*0.85)))
		re = append(re, math.Max(r[n-1]*math.Sqrt(1.0-t*t), 0.0008))
	}
	return ce, re
}

type geoItem struct {
	c, ce []V3
	r, re []float64
	tris  int
}

type heapItem struct {
	key float64
	k   int
}

type budgetHeap []heapItem

func (h budgetHeap) Len() int { return len(h) }
func (h budgetHeap) Less(i, j int) bool {
	if h[i].key != h[j].key {
		return h[i].key < h[j].key
	}
	return h[i].k < h[j].k
}
func (h budgetHeap) Swap(i, j int)       { h[i], h[j] = h[j], h[i] }
func (h *budgetHeap) Push(x interface{}) { *h = append(*h, x.(heapItem)) }
func (h *budgetHeap) Pop() interface{} {
	old := *h
	x := old[len(old)-1]
	*h = old[:len(old)-1]
	return x
}

type axisRec struct {
	parent              int32
	level               uint32
	attach              float64
	first, count, flags uint32
}

type leafRec struct {
	p, dir, side V3
	len, wid     float64
	axis         uint32
	s            float64
}

// Python's round(x, n): the value correctly rounded to n decimals.
func roundTo(x float64, n int) float64 {
	v, _ := strconv.ParseFloat(strconv.FormatFloat(x, 'f', n, 64), 64)
	return v
}

// Stats is what a conversion reports (build_grown.py reads it).
type Stats struct {
	Bytes        int           `json:"bytes"`
	WoodAxes     int           `json:"wood_axes"`
	Levels       [4]int        `json:"levels"`
	Roots        int           `json:"roots"`
	WoodTris     int           `json:"wood_tris"`
	Branches     int           `json:"branches"`
	BranchesKept int           `json:"branches_kept"`
	Points       int           `json:"points"`
	Twigs        int           `json:"twigs"`
	LeafArea     float64       `json:"leaf_area"`
	Leaves       int           `json:"leaves"`
	LeafGrow     float64       `json:"leaf_grow"`
	LeafGap      [2]float64    `json:"leaf_gap"`
	LeavesOn     float64       `json:"leaves_on"`
	ButtR        float64       `json:"butt_r"`
	Thin         float64       `json:"thin"`
	Limb         float64       `json:"limb"`
	Height       float64       `json:"height"`
	Box          [2][3]float64 `json:"box"`
}

// convert makes one grown tree file of a raw export (grove_convert's job; tools/trees/FORMAT.md "The converter").
func convert(j *Job) (*Stats, error) {
	raw, err := loadRaw(j.Raw)
	if err != nil {
		return nil, err
	}
	br := raw.Branches
	if len(br) == 0 || br[0].Parent >= 0 {
		return nil, errors.New("no trunk first")
	}
	for i := 1; i < len(br); i++ {
		if br[i].Parent >= 0 && br[i].Parent >= i {
			return nil, errors.New("a branch before its parent")
		}
	}
	thin, limb := slenderize(br, j.DbhRatio, j.LimbRatio)

	// Every branch that could be kept (the living, the dead from DeadR on, under such a parent) simplified (engine
	// space), with its level (by its radius, never above its parent's) and its triangles from the eye.
	eye := toEngine(br[0].P[0]).add(eyeOffset)
	geo := make([]*geoItem, len(br))
	level := make([]int, len(br))
	kids := make([][]int, len(br))
	var order []int
	for i, b := range br {
		if len(b.P) < 2 || len(b.R) != len(b.P) || (b.Dead && b.R[0] < j.DeadR) || (b.Parent >= 0 && geo[b.Parent] == nil) {
			continue
		}
		p := make([]V3, len(b.P))
		r := make([]float64, len(b.R))
		for k := range b.P {
			p[k] = toEngine(b.P[k])
			r[k] = math.Max(b.R[k], 0.0008)
		}
		var keep []int
		if b.Parent < 0 {
			keep = rdp(p, r, trunkTolK, trunkTolMin)
		} else {
			s := arclen(p)
			keep = rdp(p, r, tolK, math.Max(tolMin, tolLen*s[len(s)-1]))
		}
		c, rr := make([]V3, len(keep)), make([]float64, len(keep))
		for k, x := range keep {
			c[k], rr[k] = p[x], r[x]
		}
		lv := 0
		if b.Parent < 0 {
			c, rr = flared(c, rr, j.RootFlare)
		} else {
			cls := 3
			if rr[0] >= levelR1 {
				cls = 1
			} else if rr[0] >= levelR2 {
				cls = 2
			}
			lv = max(cls, level[b.Parent], 1)
			kids[b.Parent] = append(kids[b.Parent], i)
		}
		level[i] = lv
		ce, re := roundedEnd(c, rr)
		geo[i] = &geoItem{c: c, r: rr, ce: ce, re: re, tris: drawnTris(ce, re, lv, eye)}
		order = append(order, i)
	}
	if geo[0] == nil {
		return nil, errors.New("the trunk has no wood")
	}
	trunk := geo[0].c
	g := &rng{uint64(crc32.ChecksumIEEE([]byte(filepath.Base(j.Raw))))}
	roots := surfaceRoots(trunk, breastRadius(trunk[1:], geo[0].r[1:]), g, j.Roots, j.RootReach)

	// The foliage The Grove grew: each twig's leaves (a conifer's needles gathered into tufts) at the sizes the engine
	// draws them with (the photographed layers'), LeafKeep of them alike along every twig, at most LeavesPerM a metre of
	// the tree's height (the area of the rest kept by up to LeafGrowCap squared).
	parts := map[string]*twigPart{}
	var twigs group
	var mu sync.Mutex
	for name, m := range raw.Meshes {
		twigs.Go(func() {
			p := twigParts(m, j.Tufts)
			mu.Lock()
			parts[name] = &p
			mu.Unlock()
		})
	}
	twigs.Wait()
	uses := map[string]int{}
	for _, in := range raw.Instances {
		if parts[in.O] == nil {
			return nil, fmt.Errorf("a twig of no mesh: %s", in.O)
		}
		if len(parts[in.O].lines) == 0 {
			return nil, fmt.Errorf("the twig %s has no wood", in.O)
		}
		uses[in.O]++
	}
	type lenCount struct {
		v float64
		n int
	}
	var lens []lenCount
	total := 0
	for name, n := range uses {
		for _, f := range parts[name].leaves {
			lens = append(lens, lenCount{f.len, n})
			total += n
		}
	}
	med := 1.0
	if total > 0 {
		sort.Slice(lens, func(a, b int) bool { return lens[a].v < lens[b].v })
		at := func(k int) float64 {
			for _, lc := range lens {
				if k < lc.n {
					return lc.v
				}
				k -= lc.n
			}
			return lens[len(lens)-1].v
		}
		if total%2 == 1 {
			med = at(total / 2)
		} else {
			med = (at(total/2-1) + at(total/2)) / 2
		}
	}
	leafDims := func(f *leaf) (float64, float64) {
		if j.Tufts > 0 {
			return f.len * j.LeafScale, f.wid * j.LeafScale
		}
		k := j.LeafScale
		if j.LeafLen > 0 {
			k = j.LeafScale * (j.LeafLen / med)
		}
		if j.LeafAspect > 0 {
			return f.len * k, f.len * k / j.LeafAspect
		}
		return f.len * k, f.wid * k
	}
	// The leaves kept along a twig of n: LeafKeep of them, evenly.
	keptOf := func(n int) []int {
		var ks []int
		for x := 0; x < n; x++ {
			if math.Floor(float64(x+1)*j.LeafKeep) > math.Floor(float64(x)*j.LeafKeep) {
				ks = append(ks, x)
			}
		}
		return ks
	}
	for _, p := range parts {
		p.area = make([]float64, len(p.leaves))
		for i := range p.leaves {
			l, w := leafDims(&p.leaves[i])
			p.area[i] = l * w * bladeFill
		}
		p.sum = pairwiseSum(p.area)
	}
	insts := raw.Instances
	area := make([]float64, len(insts))
	feet := make([]V3, len(insts))
	nAll := 0.0
	for i := range insts {
		p := parts[insts[i].O]
		area[i] = p.sum * j.LeafKeep
		feet[i] = toEngine(xform(&insts[i].M, p.lines[0].p[0]))
		nAll += float64(len(keptOf(len(p.leaves))))
	}
	height := math.Inf(-1)
	for _, i := range order {
		for _, q := range geo[i].ce {
			height = math.Max(height, q[1])
		}
	}
	height -= trunk[0][1]
	budget := math.Inf(1)
	if j.LeavesPerM > 0 {
		budget = j.LeavesPerM * height
	}

	// What a branch shows: the foliage of the twigs whose feet are nearest it, its own silhouette, and its descendants'.
	var samp []V3
	var lab []int
	for _, i := range order {
		c := geo[i].c
		s := arclen(c)
		cols := [3][]float64{column(c, 0), column(c, 1), column(c, 2)}
		for _, t := range linspace(s[len(s)-1], max(int(math.Ceil(s[len(s)-1]/carryStep)), 1)+1) {
			samp = append(samp, V3{interp(t, s, cols[0]), interp(t, s, cols[1]), interp(t, s, cols[2])})
			lab = append(lab, i)
		}
	}
	show := make([]float64, len(br))
	if len(feet) > 0 {
		kd := newKD(samp)
		near := make([]int, len(feet))
		parallelRange(len(feet), func(lo, hi int) {
			for i := lo; i < hi; i++ {
				_, near[i] = kd.nearest(feet[i])
			}
		})
		for i, k := range near {
			show[lab[k]] += area[i]
		}
	}
	for _, i := range order {
		c, r := geo[i].c, geo[i].r
		sil := make([]float64, len(c)-1)
		for k := range sil {
			sil[k] = c[k+1].sub(c[k]).norm() * (r[k] + r[k+1])
		}
		show[i] += pairwiseSum(sil)
	}
	for x := len(order) - 1; x >= 0; x-- {
		if i := order[x]; i != 0 {
			pi := br[i].Parent
			if pi < 0 {
				pi += len(br)
			}
			show[pi] += show[i]
		}
	}

	// The budget: the trunk and its roots, then the branch that shows the most for its triangles among those on kept
	// wood, while it fits.
	woodTris := geo[0].tris
	for _, rl := range roots {
		woodTris += drawnTris(rl.p, rl.r, 1, eye)
	}
	kept := make([]bool, len(br))
	kept[0] = true
	nKept := 1
	h := &budgetHeap{}
	for _, k := range kids[0] {
		*h = append(*h, heapItem{-show[k] / float64(geo[k].tris), k})
	}
	heap.Init(h)
	for h.Len() > 0 {
		i := heap.Pop(h).(heapItem).k
		if woodTris+geo[i].tris > j.WoodTris {
			continue
		}
		kept[i] = true
		nKept++
		woodTris += geo[i].tris
		for _, k := range kids[i] {
			heap.Push(h, heapItem{-show[k] / float64(geo[k].tris), k})
		}
	}

	index := make([]int, len(br))
	var axes []axisRec
	var points []V3
	var radii []float64
	var keptOrder []int
	for i := range br {
		if !kept[i] {
			continue
		}
		gi := geo[i]
		b := br[i]
		parent, attach := -1, 0.0
		if b.Parent >= 0 {
			parent = index[b.Parent]
			attach, _ = project(geo[b.Parent].c, gi.c[0])
		}
		index[i] = len(axes)
		flags := uint32(0)
		if b.Dead {
			flags = deadFlag
		}
		axes = append(axes, axisRec{int32(parent), uint32(level[i]), attach, uint32(len(points)), uint32(len(gi.ce)), flags})
		points = append(points, gi.ce...)
		radii = append(radii, gi.re...)
		keptOrder = append(keptOrder, i)
	}
	for _, rl := range roots {
		at, _ := project(trunk, rl.p[0])
		axes = append(axes, axisRec{0, 1, at, uint32(len(points)), uint32(len(rl.p)), rootFlag})
		points = append(points, rl.p...)
		radii = append(radii, rl.r...)
	}

	// The living wood kept, sampled along its centre lines: a leaf grows on the wood nearest it.
	var owner []int
	var at []float64
	samp = samp[:0]
	for _, i := range keptOrder {
		if br[i].Dead {
			continue
		}
		c := geo[i].c
		s := arclen(c)
		for k := 0; k+1 < len(c); k++ {
			n := max(int(math.Ceil((s[k+1]-s[k])/sampleStep)), 1)
			for x := 0; x < n; x++ {
				t := float64(x) / float64(n)
				samp = append(samp, c[k].add(c[k+1].sub(c[k]).mul(t)))
				owner = append(owner, i)
				at = append(at, s[k]+(s[k+1]-s[k])*t)
			}
		}
		samp = append(samp, c[len(c)-1])
		owner = append(owner, i)
		at = append(at, s[len(s)-1])
	}
	wood := newKD(samp)

	// The leaves: the twigs that grow on the kept wood (their feet within twigOn of it) first, as many taken - evenly in
	// a space-filling order of their feet - as hold the budget, then, while it is not held, the nearest of the others;
	// their leaves grown by up to LeafGrowCap to keep the area. Each leaf stays where it grew, on the living wood kept
	// nearest it; one beyond LeafReach of that wood is drawn along the way to it to that distance, so that no leaf
	// stands in the air.
	grow := 1.0
	if nAll > budget {
		grow = math.Min(j.LeafGrowCap, math.Sqrt(nAll/budget))
	}
	var leaves []leafRec
	var gaps []float64
	leafArea, onShare := 0.0, 0.0
	if nAll > 0 && len(samp) > 0 {
		footGap := make([]float64, len(feet))
		nOn := 0.0
		for i, f := range feet {
			footGap[i], _ = wood.nearest(f)
			if footGap[i] <= twigOn {
				nOn += float64(len(keptOf(len(parts[insts[i].O].leaves))))
			}
		}
		onShare = nOn / nAll
		fmin := V3{math.Inf(1), math.Inf(1), math.Inf(1)}
		for _, f := range feet {
			for a := 0; a < 3; a++ {
				fmin[a] = math.Min(fmin[a], f[a])
			}
		}
		codes := make([]uint64, len(feet))
		for i, f := range feet {
			var q [3]uint64
			for a := 0; a < 3; a++ {
				q[a] = uint64(math.Floor((f[a] - fmin[a]) / 0.02))
			}
			codes[i] = morton(q)
		}
		ord := make([]int, len(feet))
		for i := range ord {
			ord[i] = i
		}
		sort.SliceStable(ord, func(a, b int) bool {
			oa, ob := footGap[ord[a]] <= twigOn, footGap[ord[b]] <= twigOn
			if oa != ob {
				return oa
			}
			if oa {
				return codes[ord[a]] < codes[ord[b]]
			}
			return footGap[ord[a]] < footGap[ord[b]]
		})
		share := math.Min(1, budget/math.Max(nOn, 1))
		run, taken := 0.0, 0.0
		for _, ii := range ord {
			part := parts[insts[ii].O]
			ks := keptOf(len(part.leaves))
			if len(ks) == 0 {
				continue
			}
			n := float64(len(ks))
			if footGap[ii] <= twigOn {
				run += share * n
				if run < 0.5*n {
					continue
				}
				run -= n
			} else if taken+0.5*n > budget {
				break
			}
			taken += n
			m := &insts[ii].M
			for _, x := range ks {
				f := &part.leaves[x]
				b := toEngine(xform(m, f.p))
				dr := unit(toEngine(xdir(m, f.dir)), yAxis)
				up := toEngine(xdir(m, f.up))
				up = unit(up.sub(dr.mul(up.dot(dr))), unit(dr.cross(V3{0, 0, 1}), yAxis))
				// (cross(dir, side) is the leaf's upper side.)
				side := unit(up.cross(dr), yAxis)
				l, w := leafDims(f)
				l, w = math.Min(l*grow, leafSize), math.Min(w*grow, leafSize)
				d, kk := wood.nearest(b)
				gaps = append(gaps, d)
				if d > j.LeafReach {
					b = samp[kk].add(b.sub(samp[kk]).mul(j.LeafReach / d))
				}
				leaves = append(leaves, leafRec{b, dr, side, l, w, uint32(index[owner[kk]]), at[kk]})
				leafArea += l * w * bladeFill
			}
		}
	}

	var buf bytes.Buffer
	le := binary.LittleEndian
	w := func(v interface{}) { _ = binary.Write(&buf, le, v) }
	buf.WriteString("DTGR")
	w([7]uint32{3, uint32(len(axes)), uint32(len(points)), uint32(len(leaves)), 0, 0, 0})
	for _, a := range axes {
		w(a.parent)
		w(a.level)
		w(float32(a.attach))
		w([3]uint32{a.first, a.count, a.flags})
	}
	for i, q := range points {
		w([4]float32{float32(q[0]), float32(q[1]), float32(q[2]), float32(radii[i])})
	}
	for _, l := range leaves {
		w([11]float32{float32(l.p[0]), float32(l.p[1]), float32(l.p[2]), float32(l.dir[0]), float32(l.dir[1]),
			float32(l.dir[2]), float32(l.side[0]), float32(l.side[1]), float32(l.side[2]), float32(l.len), float32(l.wid)})
		w(l.axis)
		w(float32(l.s))
	}
	if err := os.MkdirAll(filepath.Dir(j.Out), 0o755); err != nil {
		return nil, err
	}
	tmp := j.Out + ".tmp"
	if err := os.WriteFile(tmp, buf.Bytes(), 0o644); err != nil {
		return nil, err
	}
	if err := os.Rename(tmp, j.Out); err != nil {
		return nil, err
	}

	st := &Stats{Bytes: buf.Len(), WoodAxes: len(axes), Roots: len(roots), WoodTris: woodTris, Branches: len(order),
		BranchesKept: nKept, Points: len(points), Twigs: len(insts), LeafArea: roundTo(leafArea, 1),
		Leaves: len(leaves), LeafGrow: roundTo(grow, 3), LeavesOn: roundTo(onShare, 4), ButtR: roundTo(radii[0], 3), Thin: roundTo(thin, 3), Limb: roundTo(limb, 3)}
	for _, a := range axes {
		if a.flags != rootFlag && a.level < 4 {
			st.Levels[a.level]++
		}
	}
	if len(gaps) > 0 {
		sort.Float64s(gaps)
		st.LeafGap = [2]float64{roundTo(quantileSorted(gaps, 0.5), 3), roundTo(quantileSorted(gaps, 0.9), 3)}
	}
	lo, hi := V3{math.Inf(1), math.Inf(1), math.Inf(1)}, V3{math.Inf(-1), math.Inf(-1), math.Inf(-1)}
	for _, q := range points {
		for a := 0; a < 3; a++ {
			lo[a], hi[a] = math.Min(lo[a], q[a]), math.Max(hi[a], q[a])
		}
	}
	st.Height = roundTo(hi[1], 2)
	for a := 0; a < 3; a++ {
		st.Box[0][a], st.Box[1][a] = roundTo(lo[a], 2), roundTo(hi[a], 2)
	}
	return st, nil
}
