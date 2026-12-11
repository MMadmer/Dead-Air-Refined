// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// grove_convert makes grown tree files (.dtgr version 3, tools/trees/FORMAT.md) of The Grove's raw exports, every
// tree of a list at once on every core (build_grown.py hands it the list).
//
//	grove_convert -jobs <jobs.json> [-threads N]
//	grove_convert [flags] <raw.json> <out.dtgr>
//
// A list is a JSON array of jobs, each the keys of Job (raw, out, stats and the card's size at the least); one line of
// JSON a job is printed as it ends ({"raw", "seconds", "error"}), and the exit code is 1 when any failed.
package main

import (
	"bytes"
	"encoding/json"
	"flag"
	"fmt"
	"os"
	"runtime"
	"sort"
	"sync"
	"time"
)

// Job is one conversion: the raw export, the file and the stats to write, and how the tree is made (grove_convert's
// former arguments, tools/trees/FORMAT.md "The converter").
type Job struct {
	Raw         string  `json:"raw"`
	Out         string  `json:"out"`
	Stats       string  `json:"stats"`
	CardLen     float64 `json:"card_len"`
	CardWid     float64 `json:"card_wid"`
	CardArea    float64 `json:"card_area"`
	WoodTris    int     `json:"wood_tris"`
	CardMax     int     `json:"card_max"`
	DeadR       float64 `json:"dead_r"`
	Tufts       float64 `json:"tufts"`
	LeafLen     float64 `json:"leaf_len"`
	LeafAspect  float64 `json:"leaf_aspect"`
	LeafScale   float64 `json:"leaf_scale"`
	LeafKeep    float64 `json:"leaf_keep"`
	LeavesPerM  float64 `json:"leaves_per_m"`
	LeafGrowCap float64 `json:"leaf_grow_cap"`
	RootFlare   float64 `json:"root_flare"`
	Roots       int     `json:"roots"`
	RootReach   float64 `json:"root_reach"`
	DbhRatio    float64 `json:"dbh_ratio"`
}

func defaultJob() Job {
	return Job{WoodTris: 25000, CardMax: 7500, DeadR: 0.006, LeafScale: 1, LeafKeep: 1, LeafGrowCap: 1.6,
		RootFlare: 0.6, Roots: 6, RootReach: 4.5}
}

func (j *Job) check() error {
	if j.Raw == "" || j.Out == "" {
		return fmt.Errorf("a job without raw or out")
	}
	if j.CardLen <= 0 || j.CardWid <= 0 || j.CardArea <= 0 {
		return fmt.Errorf("%s: no card size", j.Raw)
	}
	return nil
}

type result struct {
	Raw     string  `json:"raw"`
	Seconds float64 `json:"seconds"`
	Error   string  `json:"error,omitempty"`
}

func run(j *Job) (r result) {
	t0 := time.Now()
	r.Raw = j.Raw
	// A conversion that panics is this job's error: the other jobs go on.
	defer func() {
		if p := recover(); p != nil {
			r.Error = fmt.Sprintf("the conversion failed: %v", p)
		}
		r.Seconds = time.Since(t0).Seconds()
	}()
	st, err := convert(j)
	if err == nil && j.Stats != "" {
		var data []byte
		if data, err = json.MarshalIndent(st, "", " "); err == nil {
			err = os.WriteFile(j.Stats, data, 0o644)
		}
	}
	if err != nil {
		r.Error = err.Error()
	} else if j.Stats == "" {
		data, _ := json.Marshal(st)
		fmt.Println(string(data))
	}
	return r
}

func readJobs(path string) ([]Job, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	var raw []json.RawMessage
	if err := json.Unmarshal(data, &raw); err != nil {
		return nil, err
	}
	jobs := make([]Job, len(raw))
	for i, r := range raw {
		jobs[i] = defaultJob()
		dec := json.NewDecoder(bytes.NewReader(r))
		dec.DisallowUnknownFields()
		if err := dec.Decode(&jobs[i]); err != nil {
			return nil, fmt.Errorf("job %d: %w", i, err)
		}
		if err := jobs[i].check(); err != nil {
			return nil, err
		}
	}
	return jobs, nil
}

func main() {
	j := defaultJob()
	jobsPath := flag.String("jobs", "", "a JSON array of jobs")
	threads := flag.Int("threads", runtime.NumCPU(), "conversions at once")
	flag.StringVar(&j.Stats, "stats", "", "the stats file")
	flag.Float64Var(&j.CardLen, "card-len", 0, "the card's element length (m)")
	flag.Float64Var(&j.CardWid, "card-wid", 0, "the card's element width (m)")
	flag.Float64Var(&j.CardArea, "card-area", 0, "the leaf area one card carries (m2)")
	flag.IntVar(&j.WoodTris, "wood-tris", j.WoodTris, "the wood's triangles at most")
	flag.IntVar(&j.CardMax, "card-max", j.CardMax, "the cards at most")
	flag.Float64Var(&j.DeadR, "dead-r", j.DeadR, "the thinnest dead branch kept (m)")
	flag.Float64Var(&j.Tufts, "tufts", 0, "a conifer's needle tuft (m)")
	flag.Float64Var(&j.LeafLen, "leaf-len", 0, "the leaves' median length (m)")
	flag.Float64Var(&j.LeafAspect, "leaf-aspect", 0, "the leaves' length over width")
	flag.Float64Var(&j.LeafScale, "leaf-scale", j.LeafScale, "the leaves' scale")
	flag.Float64Var(&j.LeafKeep, "leaf-keep", j.LeafKeep, "the share of the leaves kept")
	flag.Float64Var(&j.LeavesPerM, "leaves-per-m", 0, "the leaves a metre of height at most")
	flag.Float64Var(&j.LeafGrowCap, "leaf-grow-cap", j.LeafGrowCap, "the most the kept leaves grow")
	flag.Float64Var(&j.RootFlare, "root-flare", j.RootFlare, "the trunk's flare at the ground")
	flag.IntVar(&j.Roots, "roots", j.Roots, "the surface roots")
	flag.Float64Var(&j.RootReach, "root-reach", j.RootReach, "a root's length in breast-height radii")
	flag.Float64Var(&j.DbhRatio, "dbh-ratio", 0, "the breast-height diameter a metre of height over which the wood thins alike (0: none)")
	flag.Parse()

	var jobs []Job
	if *jobsPath != "" {
		var err error
		if jobs, err = readJobs(*jobsPath); err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(2)
		}
	} else {
		if flag.NArg() != 2 {
			fmt.Fprintln(os.Stderr, "usage: grove_convert -jobs <jobs.json> | [flags] <raw.json> <out.dtgr>")
			os.Exit(2)
		}
		j.Raw, j.Out = flag.Arg(0), flag.Arg(1)
		if err := j.check(); err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(2)
		}
		jobs = []Job{j}
	}

	// The largest raw exports first, so the last to end is a small one.
	sizes := make([]int64, len(jobs))
	for i := range jobs {
		if fi, err := os.Stat(jobs[i].Raw); err == nil {
			sizes[i] = fi.Size()
		}
	}
	order := make([]int, len(jobs))
	for i := range order {
		order[i] = i
	}
	sort.SliceStable(order, func(a, b int) bool { return sizes[order[a]] > sizes[order[b]] })

	work := make(chan int)
	out := make(chan result)
	var wg sync.WaitGroup
	for w := 0; w < max(1, min(*threads, len(jobs))); w++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for i := range work {
				out <- run(&jobs[i])
			}
		}()
	}
	go func() {
		for _, i := range order {
			work <- i
		}
		close(work)
		wg.Wait()
		close(out)
	}()
	failed := 0
	for r := range out {
		if r.Error != "" {
			failed++
		}
		if *jobsPath != "" || r.Error != "" {
			data, _ := json.Marshal(r)
			fmt.Println(string(data))
		}
	}
	if failed > 0 {
		os.Exit(1)
	}
}
