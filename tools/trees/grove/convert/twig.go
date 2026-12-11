// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

package main

import (
	"container/heap"
	"math"
	"sort"
	"strings"
)

const (
	// The generator's blade fill (da_shrub_gen.cpp kBladeFill): a leaf's area from its element's length and width.
	bladeFill = 0.67
	// The thickest stem (m, a radius) a twig is given.
	stemR = 0.006
	// A twig's wood is sliced by the distance along its surface from its foot every skelStep (m); a side shoot shorter
	// than skelMin (m) is left to the shoot it grows from.
	skelStep, skelMin = 0.008, 0.03
	// The farthest (m) a leaf's base stands from its twig's wood: a stalk the wood lacks would leave the blade in the air.
	leafReach = 0.012
)

type line struct {
	p      []V3
	r      []float64
	parent int
}

type leaf struct {
	p, dir, up V3
	len, wid   float64
	line       int
}

// A twig mesh made ready: its wood's centre lines (the first from the twig's origin), its leaves or tufts, each one's
// area as the engine drew it and their sum.
type twigPart struct {
	lines  []line
	leaves []leaf
	area   []float64
	sum    float64
}

func uniqueIDs(ts []tri) []int {
	set := map[int]struct{}{}
	for _, t := range ts {
		for _, i := range t.ids {
			set[i] = struct{}{}
		}
	}
	out := make([]int, 0, len(set))
	for i := range set {
		out = append(out, i)
	}
	sort.Ints(out)
	return out
}

func gather(v []V3, ids []int) []V3 {
	out := make([]V3, len(ids))
	for i, id := range ids {
		out[i] = v[id]
	}
	return out
}

type unionFind []int

func newUnionFind(n int) unionFind {
	u := make(unionFind, n)
	for i := range u {
		u[i] = i
	}
	return u
}

func (u unionFind) find(a int) int {
	for u[a] != a {
		u[a] = u[u[a]]
		a = u[a]
	}
	return a
}

func (u unionFind) join(a, b int) {
	if a, b = u.find(a), u.find(b); a != b {
		u[b] = a
	}
}

type edge struct {
	to int
	w  float64
}

type distItem struct {
	d float64
	v int
}

type distHeap []distItem

func (h distHeap) Len() int            { return len(h) }
func (h distHeap) Less(i, j int) bool  { return h[i].d < h[j].d }
func (h distHeap) Swap(i, j int)       { h[i], h[j] = h[j], h[i] }
func (h *distHeap) Push(x interface{}) { *h = append(*h, x.(distItem)) }
func (h *distHeap) Pop() interface{} {
	old := *h
	x := old[len(old)-1]
	*h = old[:len(old)-1]
	return x
}

// The shortest distance from any of the roots over the graph; an unreached vertex 0.
func dijkstra(adj [][]edge, roots []int) []float64 {
	dist := make([]float64, len(adj))
	for i := range dist {
		dist[i] = math.Inf(1)
	}
	h := &distHeap{}
	for _, r := range roots {
		dist[r] = 0
		heap.Push(h, distItem{0, r})
	}
	for h.Len() > 0 {
		it := heap.Pop(h).(distItem)
		if it.d > dist[it.v] {
			continue
		}
		for _, e := range adj[it.v] {
			if nd := it.d + e.w; nd < dist[e.to] {
				dist[e.to] = nd
				heap.Push(h, distItem{nd, e.to})
			}
		}
	}
	for i, d := range dist {
		if math.IsInf(d, 1) {
			dist[i] = 0
		}
	}
	return dist
}

// A twig's wood as centre lines: every part of it (a tube, or a stem that forks) sliced by the distance along its
// surface from its foot - the part nearest the twig's origin first, from its end there, each other part from its end
// nearest the lines made before it -, each slice's pieces a point of the line, the pieces joined slice to slice. From
// the foot each line follows its longest way on, and every other way is a line of its own from the point it leaves.
// A line's first point is where it leaves its parent line (-1: the twig's branch).
func woodLines(v []V3, parts [][]tri) []line {
	type todoPart struct {
		ids []int
		ts  []tri
	}
	todo := make([]todoPart, len(parts))
	for i, ts := range parts {
		todo[i] = todoPart{uniqueIDs(ts), ts}
	}
	var lines []line
	// Each part's vertices' distances to the lines made so far (to the twig's origin before the first), kept up to date
	// by the lines each part adds; the lines' points stacked, with where each line starts.
	gap := make([][]float64, len(todo))
	low := make([]float64, len(todo))
	for k, td := range todo {
		gap[k] = make([]float64, len(td.ids))
		low[k] = math.Inf(1)
		for i, id := range td.ids {
			gap[k][i] = v[id].norm()
			low[k] = math.Min(low[k], gap[k][i])
		}
	}
	type batch struct {
		kd   *kdTree
		base int
	}
	var batches []batch
	var stacked []V3
	offs := []int{0}
	for len(todo) > 0 {
		if added := offs[len(offs)-1]; len(lines) > len(offs)-1 {
			for _, ln := range lines[len(offs)-1:] {
				stacked = append(stacked, ln.p...)
				offs = append(offs, len(stacked))
			}
			kd := newKD(stacked[added:])
			first := len(batches) == 0
			batches = append(batches, batch{kd, added})
			for k, td := range todo {
				low[k] = math.Inf(1)
				for i, id := range td.ids {
					if d, _ := kd.nearest(v[id]); first || d < gap[k][i] {
						gap[k][i] = d
					}
					low[k] = math.Min(low[k], gap[k][i])
				}
			}
		}
		pick := 0
		for k := range todo {
			if low[k] < low[pick] {
				pick = k
			}
		}
		ids, ts, gk := todo[pick].ids, todo[pick].ts, gap[pick]
		todo = append(todo[:pick], todo[pick+1:]...)
		gap = append(gap[:pick], gap[pick+1:]...)
		low = append(low[:pick], low[pick+1:]...)

		loc := make(map[int]int, len(ids))
		for i, id := range ids {
			loc[id] = i
		}
		q := gather(v, ids)
		n := len(q)
		e := make([][2]int, 0, 3*len(ts))
		for _, t := range ts {
			for x := 0; x < 3; x++ {
				e = append(e, [2]int{loc[t.ids[x]], loc[t.ids[(x+1)%3]]})
			}
		}
		// (Each edge once, with its length.)
		seen := map[[2]int]struct{}{}
		adj := make([][]edge, n)
		for _, ed := range e {
			a, b := ed[0], ed[1]
			if a > b {
				a, b = b, a
			}
			if _, ok := seen[[2]int{a, b}]; ok {
				continue
			}
			seen[[2]int{a, b}] = struct{}{}
			w := q[a].sub(q[b]).norm() + 1e-9
			adj[a] = append(adj[a], edge{b, w})
			if a != b {
				adj[b] = append(adj[b], edge{a, w})
			}
		}
		// (The foot is the ring of the part's end, so its slices are rings round the tube, not bands across it.)
		gmin := math.Inf(1)
		for _, x := range gk {
			gmin = math.Min(gmin, x)
		}
		var roots []int
		for i, x := range gk {
			if x <= gmin+0.004 {
				roots = append(roots, i)
			}
		}
		dist := dijkstra(adj, roots)
		sl := make([]int, n)
		for i, d := range dist {
			sl[i] = int(math.Floor(d / skelStep))
		}
		uf := newUnionFind(n)
		same := make([]bool, len(e))
		for k, ed := range e {
			if sl[ed[0]] == sl[ed[1]] {
				same[k] = true
				uf.join(ed[0], ed[1])
			}
		}
		lab := make([]int, n)
		rootLab := map[int]int{}
		for i := 0; i < n; i++ {
			r := uf.find(i)
			l, ok := rootLab[r]
			if !ok {
				l = len(rootLab)
				rootLab[r] = l
			}
			lab[i] = l
		}
		nNodes := len(rootLab)
		cnt := make([]float64, nNodes)
		cen := make([]V3, nNodes)
		for i := 0; i < n; i++ {
			cnt[lab[i]]++
			cen[lab[i]] = cen[lab[i]].add(q[i])
		}
		for k := range cen {
			cen[k] = cen[k].div(cnt[k])
		}
		rad := make([]float64, nNodes)
		for i := 0; i < n; i++ {
			rad[lab[i]] += q[i].sub(cen[lab[i]]).norm()
		}
		for k := range rad {
			rad[k] /= cnt[k]
		}
		nodeSl := make([]int, nNodes)
		for i := 0; i < n; i++ {
			nodeSl[lab[i]] = sl[i]
		}
		// (A piece's parent: of the pieces of earlier slices it shares an edge with, the latest - a coarse tube's edge
		// may span several slices -, and of those the one it shares the most edges with.)
		type pair struct{ hi, lo int }
		votes := map[pair]int{}
		var order []pair
		for k, ed := range e {
			if same[k] {
				continue
			}
			a, b := lab[ed[0]], lab[ed[1]]
			p := pair{b, a}
			if nodeSl[a] > nodeSl[b] {
				p = pair{a, b}
			}
			if _, ok := votes[p]; !ok {
				order = append(order, p)
			}
			votes[p]++
		}
		parent := make([]int, nNodes)
		best := make([]float64, nNodes)
		for i := range parent {
			parent[i], best[i] = -1, -1
		}
		for _, p := range order {
			key := float64(nodeSl[p.lo])*1e6 + float64(votes[p])
			if key > best[p.hi] {
				best[p.hi], parent[p.hi] = key, p.lo
			}
		}
		kids := make([][]int, nNodes)
		for x := 0; x < nNodes; x++ {
			if parent[x] >= 0 {
				kids[parent[x]] = append(kids[parent[x]], x)
			}
		}
		// (Each piece's longest way on, in slices.)
		depth := make([]float64, nNodes)
		bySl := make([]int, nNodes)
		for i := range bySl {
			bySl[i] = i
		}
		sort.SliceStable(bySl, func(i, j int) bool { return nodeSl[bySl[i]] > nodeSl[bySl[j]] })
		for _, x := range bySl {
			if len(kids[x]) > 0 {
				m := math.Inf(-1)
				for _, c := range kids[x] {
					m = math.Max(m, depth[c])
				}
				depth[x] = 1 + m
			}
		}
		type frame struct{ x, from int }
		var stack []frame
		for x := 0; x < nNodes; x++ {
			if parent[x] < 0 && nodeSl[x] == 0 {
				stack = append(stack, frame{x, -1})
			}
		}
		sort.SliceStable(stack, func(i, j int) bool { return depth[stack[i].x] < depth[stack[j].x] })
		nodeLine := map[int]int{}
		first := true
		far := 0
		for i, d := range dist {
			if d > dist[far] {
				far = i
			}
		}
		for len(stack) > 0 {
			fr := stack[len(stack)-1]
			stack = stack[:len(stack)-1]
			chain := []int{fr.x}
			for {
				last := chain[len(chain)-1]
				if len(kids[last]) == 0 {
					break
				}
				ks := append([]int(nil), kids[last]...)
				sort.SliceStable(ks, func(i, j int) bool { return depth[ks[i]] > depth[ks[j]] })
				for _, c := range ks[1:] {
					stack = append(stack, frame{c, last})
				}
				chain = append(chain, ks[0])
			}
			pts := make([]V3, len(chain))
			rr := make([]float64, len(chain))
			for i, c := range chain {
				pts[i], rr[i] = cen[c], rad[c]
			}
			par := -1
			if fr.from < 0 {
				if !first {
					continue
				}
				first = false
				if len(lines) > 0 {
					// (A part apart from the lines made before it: from the nearest point of them.)
					bd, j := math.Inf(1), -1
					for _, bt := range batches {
						if d, k := bt.kd.nearest(pts[0]); d < bd {
							bd, j = d, bt.base+k
						}
					}
					par = sort.Search(len(offs), func(i int) bool { return offs[i] > j }) - 1
					pts = append([]V3{stacked[j]}, pts...)
					rr = append([]float64{rr[0]}, rr...)
				} else if len(pts) < 2 {
					// (A twig's first part within one slice: from its foot to its farthest point.)
					pts = append(pts, q[far])
					rr = append(rr, rr...)
				}
			} else {
				fl, ok := nodeLine[fr.from]
				if !ok {
					continue
				}
				par = fl
				pts = append([]V3{cen[fr.from]}, pts...)
				rr = append([]float64{rr[0]}, rr...)
			}
			if len(pts) < 2 || (len(lines) > 0 && arclen(pts)[len(pts)-1] < skelMin) {
				continue
			}
			for _, c := range chain {
				nodeLine[c] = len(lines)
			}
			lines = append(lines, line{pts, rr, par})
		}
	}
	for li := range lines {
		ln := &lines[li]
		// (A slice's radius is its piece's spread round its middle: the foot's for the line, tapering to seven tenths.)
		s := arclen(ln.p)
		var r0 float64
		if len(ln.r) > 3 {
			r0 = median(ln.r[1:4])
		} else {
			r0 = median(ln.r)
		}
		end := math.Max(s[len(s)-1], 1e-6)
		r := make([]float64, len(s))
		for i := range s {
			r[i] = clamp(r0*(1.0-0.3*s[i]/end), 0.0008, stemR)
		}
		keep := rdp(ln.p, r, 1.0, 0.004)
		p2, r2 := make([]V3, len(keep)), make([]float64, len(keep))
		for i, k := range keep {
			p2[i], r2[i] = ln.p[k], r[k]
		}
		ln.p, ln.r = p2, r2
	}
	return lines
}

// Each leaf on the line nearest its base, its base drawn to within leafReach of it.
func onLines(lines []line, leaves []leaf) []leaf {
	for fi := range leaves {
		f := &leaves[fi]
		best, bi := math.Inf(1), 0
		for i, ln := range lines {
			if _, d := project(ln.p, f.p); d < best {
				best, bi = d, i
			}
		}
		f.line = bi
		if best > leafReach {
			p := lines[bi].p
			s := arclen(p)
			at, _ := project(p, f.p)
			k := sort.Search(len(s), func(i int) bool { return s[i] > at }) - 1
			k = min(k, len(p)-2)
			q := p[k].add(p[k+1].sub(p[k]).mul((at - s[k]) / math.Max(s[k+1]-s[k], 1e-9)))
			f.p = q.add(f.p.sub(q).mul(leafReach / best))
		}
	}
	return leaves
}

// A twig mesh's wood as centre lines and its leaves (base, midrib, upper side, length, width; the base the end nearer
// the wood), in the twig's space. With tuft (m) its needles are gathered into tufts instead: a piece of that length of
// the shoot nearest their bases is one element.
func twigParts(mesh *rawMesh, tuft float64) twigPart {
	v := mesh.V
	uf := newUnionFind(len(v))
	for _, t := range mesh.Tris {
		uf.join(t.ids[0], t.ids[1])
		uf.join(t.ids[0], t.ids[2])
	}
	var comps [][]tri
	slot := map[int]int{}
	for _, t := range mesh.Tris {
		r := uf.find(t.ids[0])
		k, ok := slot[r]
		if !ok {
			k = len(comps)
			slot[r] = k
			comps = append(comps, nil)
		}
		comps[k] = append(comps[k], t)
	}
	// (A twig pack names its materials its own way: the wood's name says twig, bark, wood, stem or branch; the rest are
	// leaves or needles. A conifer pack may give its needles the wood's material: a needle is a part of a few faces, a
	// shoot a tube of hundreds.)
	mats := make([]bool, len(mesh.Mats))
	for i, m := range mesh.Mats {
		lm := strings.ToLower(m)
		for _, w := range []string{"twig", "bark", "wood", "stem", "branch"} {
			if strings.Contains(lm, w) {
				mats[i] = true
			}
		}
	}
	isWood := func(ts []tri) bool {
		m := ts[0].mat
		return m >= 0 && m < len(mats) && mats[m] && (tuft <= 0 || len(ts) >= 24)
	}
	var wood [][]tri
	for _, ts := range comps {
		if isWood(ts) {
			wood = append(wood, ts)
		}
	}
	lines := woodLines(v, wood)
	var woodTs []tri
	for _, ts := range wood {
		woodTs = append(woodTs, ts...)
	}
	woodKD := newKD(gather(v, uniqueIDs(woodTs)))
	var blades []leaf
	for _, ts := range comps {
		if isWood(ts) {
			continue
		}
		p := gather(v, uniqueIDs(ts))
		c, sv, vt, rows := pca(p)
		if rows < 2 {
			continue
		}
		ax, across := vt[0], vt[1]
		umin, umax, wmin, wmax := math.Inf(1), math.Inf(-1), math.Inf(1), math.Inf(-1)
		for _, q := range p {
			d := q.sub(c)
			u, w := d.dot(ax), d.dot(across)
			umin, umax = math.Min(umin, u), math.Max(umax, u)
			wmin, wmax = math.Min(wmin, w), math.Max(wmax, w)
		}
		if tuft > 0 {
			// (A needle, or a pair of them, is long and thin whatever its triangles.)
			if umax-umin < 2.0*(wmax-wmin) {
				continue
			}
		} else if sv[0]/math.Sqrt(float64(len(p))) < 0.015 || len(ts) < 20 {
			// (Fruit and their cups are round, their stalks two faces: a leaf is long.)
			continue
		}
		var n V3
		for _, t := range ts {
			a, b, cc := v[t.ids[0]], v[t.ids[1]], v[t.ids[2]]
			n = n.add(b.sub(a).cross(cc.sub(a)))
		}
		var up V3
		if rows > 2 {
			up = vt[2]
			if vt[2].dot(n) < 0 {
				up = vt[2].neg()
			}
		} else {
			up = unit(ax.cross(across), yAxis)
		}
		d1, _ := woodKD.nearest(c.add(ax.mul(umax)))
		d0, _ := woodKD.nearest(c.add(ax.mul(umin)))
		if d1 < d0 {
			ax = ax.neg()
			umin, umax = -umax, -umin
		}
		mid := c.add(across.mul(0.5 * (wmin + wmax)))
		blades = append(blades, leaf{p: mid.add(ax.mul(umin)), dir: ax, up: up, len: umax - umin, wid: wmax - wmin})
	}
	if tuft <= 0 || len(blades) == 0 {
		return twigPart{lines: lines, leaves: onLines(lines, blades)}
	}

	// The tufts: each needle on the shoot nearest its base, each shoot cut into pieces of the tuft's length along its
	// own line; a piece's needles are one element along the shoot from its first base, as long as its needles reach
	// along it and as wide as their tips reach round it.
	shootV := make([][]V3, len(wood))
	var all []V3
	var label []int
	for k, ts := range wood {
		shootV[k] = gather(v, uniqueIDs(ts))
		for range shootV[k] {
			label = append(label, k)
		}
		all = append(all, shootV[k]...)
	}
	near := newKD(all)
	var shootOrder []int
	byShoot := map[int][]leaf{}
	for _, f := range blades {
		_, j := near.nearest(f.p)
		k := label[j]
		if _, ok := byShoot[k]; !ok {
			shootOrder = append(shootOrder, k)
		}
		byShoot[k] = append(byShoot[k], f)
	}
	var tufts []leaf
	for _, k := range shootOrder {
		group := byShoot[k]
		q := shootV[k]
		c, _, vt, _ := pca(q)
		ln := vt[0]
		// (Along the shoot away from the twig's origin.)
		amax, amin := 0, 0
		for i := range q {
			if q[i].dot(ln) > q[amax].dot(ln) {
				amax = i
			}
			if q[i].norm() < q[amin].norm() {
				amin = i
			}
		}
		if amax == amin {
			ln = ln.neg()
		}
		tb := make([]float64, len(group))
		tbmin := math.Inf(1)
		for i, f := range group {
			tb[i] = f.p.sub(c).dot(ln)
			tbmin = math.Min(tbmin, tb[i])
		}
		piece := make([]int, len(group))
		var pieces []int
		has := map[int]bool{}
		for i := range group {
			piece[i] = int(math.Floor((tb[i] - tbmin) / tuft))
			if !has[piece[i]] {
				has[piece[i]] = true
				pieces = append(pieces, piece[i])
			}
		}
		sort.Ints(pieces)
		for _, j := range pieces {
			var members []leaf
			for i, f := range group {
				if piece[i] == j {
					members = append(members, f)
				}
			}
			tmin, tmax := math.Inf(1), math.Inf(-1)
			for _, f := range members {
				t := f.p.sub(c).dot(ln)
				tmin, tmax = math.Min(tmin, t), math.Max(tmax, t)
			}
			for _, f := range members {
				t := f.p.add(f.dir.mul(f.len)).sub(c).dot(ln)
				tmin, tmax = math.Min(tmin, t), math.Max(tmax, t)
			}
			start := c.add(ln.mul(tmin))
			across := make([]float64, len(members))
			var up V3
			for i, f := range members {
				rel := f.p.add(f.dir.mul(f.len)).sub(start)
				across[i] = rel.sub(ln.mul(rel.dot(ln))).norm()
				up = up.add(f.up)
			}
			up = unit(up.div(float64(len(members))), yAxis)
			up = unit(up.sub(ln.mul(up.dot(ln))), unit(ln.cross(V3{0, 0, 1}), yAxis))
			sort.Float64s(across)
			width := math.Max(2.0*quantileSorted(across, 0.9), 0.004)
			tufts = append(tufts, leaf{p: start, dir: ln, up: up, len: math.Max(tmax-tmin, 0.01), wid: math.Min(width, 0.99)})
		}
	}
	return twigPart{lines: lines, leaves: onLines(lines, tufts)}
}
