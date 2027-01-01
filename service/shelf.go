package main

// The MODELS tab: what there is, what is on this MPC.

import (
	"cmp"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"syscall"
)

type shelf struct {
	models []model
	owned  []model // the user's own among them
	used   string  // ids: the one that splits
	look   string  // and the one whose details were opened
	open   bool
	group  int       // of groups: which models are listed
	snap   *snapshot // while publish runs
	had    []string  // the places models could be when last looked
	sure   bool      // asking whether to remove it
	dlBusy bool
	dlText string // progress, or what went wrong
	dlProg float64
}

// groups are the buttons under the list, in the order of GROUPS in plugin/engine.c.
var groups = []string{"", "instruments", "vocals", "cleanup"}

// modelDir is the one folder an update of the plugin keeps, so what the user chose is there too.
func (s *service) modelDir() string { return filepath.Join(s.dir, "models") }

const driveDir = "steMPC Models" // on a drive the user chose for downloads

// stores are the places to download to: with the plugin, then each other attached drive.
func (s *service) stores() []string {
	l := []string{s.modelDir()}
	for _, d := range s.attached() {
		if !strings.HasPrefix(s.dir, d+"/") {
			l = append(l, filepath.Join(d, driveDir))
		}
	}
	return l
}

func (s *service) attached() []string {
	if s.snap != nil {
		return s.snap.drives
	}
	if s.drives == nil {
		return nil
	}
	return forModels(s.drives())
}

// snapshot is what is on the drives, read once for all the questions a screen has. Asking the drives for each model took
// more than a second.
type snapshot struct {
	drives []string
	size   map[string]int64 // of the files in shelves()
}

func (s *service) takeSnapshot() *snapshot {
	n := &snapshot{drives: s.attached(), size: map[string]int64{}}
	for _, d := range s.shelves() {
		l, _ := os.ReadDir(d)
		for _, e := range l {
			if strings.Contains(e.Name(), ".gguf") && !strings.HasPrefix(e.Name(), ".") {
				if st, err := e.Info(); err == nil && st.Mode().IsRegular() {
					n.size[filepath.Join(d, e.Name())] = st.Size()
				}
			}
		}
	}
	return n
}

func (s *service) isIn(m model, dir string) bool {
	if s.snap != nil {
		return m.kept() > 0 && s.snap.size[m.path(dir)] == m.kept()
	}
	return m.installed(dir)
}

func (s *service) partIn(m model, dir string) bool {
	for _, e := range []string{".part", ".gen1"} { // .gen1: downloaded, but not converted yet
		p := m.path(dir) + e
		if s.snap != nil {
			if _, ok := s.snap.size[p]; ok {
				return true
			}
		} else if _, err := os.Stat(p); err == nil {
			return true
		}
	}
	return false
}

// shelves are all the places a model can be. The plugin's own drive may have a folder too, from when steMPC was on another.
func (s *service) shelves() []string {
	l := []string{s.modelDir()}
	for _, d := range s.attached() {
		l = append(l, filepath.Join(d, driveDir))
	}
	return l
}

// place is the name of the drive one of those is on.
func (s *service) place(dir string) string {
	for _, d := range s.attached() {
		if d != "/nvme" && strings.HasPrefix(dir, d+"/") {
			return filepath.Base(d)
		}
	}
	return "Internal"
}

// store is where downloads go. A drive that isn't there leaves the plugin's own folder.
func (s *service) store() string {
	if p := filepath.Join(s.Drive, driveDir); s.Drive != "" && slices.Contains(s.stores(), p) {
		return p
	}
	return s.modelDir()
}

// nextStore goes to the next place for downloads. Models that are here stay where they are.
func (s *service) nextStore() {
	l := s.stores()
	i := slices.Index(l, s.store()) + 1
	s.Drive = ""
	if i < len(l) {
		s.Drive = filepath.Dir(l[i])
	}
	s.saveSettings()
}

// home is the folder a model is in, or a download of it that was broken off; else where it would go.
func (s *service) home(m model) string {
	l := s.shelves()
	for _, d := range l {
		if s.isIn(m, d) {
			return d
		}
	}
	for _, d := range l {
		if s.partIn(m, d) {
			return d
		}
	}
	return s.store()
}

func (s *service) has(m model) bool { return s.isIn(m, s.home(m)) }

func (s *service) broken(m model) bool { return s.partIn(m, s.home(m)) }

func (s *service) byID(id string) model {
	for _, m := range s.models {
		if m.ID == id {
			return m
		}
	}
	return s.models[0]
}

func (s *service) model() model { return s.byID(s.used) }

// looked is the model whose details are on show.
func (s *service) looked() model { return s.byID(s.look) }

// listed is the models of the chosen group, sorted.
func (s *service) listed() (l []model) {
	for _, m := range s.models {
		here := s.has(m) || s.broken(m) || s.dlBusy && m.ID == s.look
		if (!m.Old || here) && (s.group == 0 || m.Group == groups[s.group]) {
			l = append(l, m)
		}
	}
	state := func(m model) int {
		switch {
		case !s.has(m):
			return 2
		case m.ID == s.used:
			return 0
		}
		return 1
	}
	slices.SortStableFunc(l, func(a, b model) int {
		by, c := s.ModelSort, 0
		switch max(by, -by) {
		case 2:
			c = cmp.Compare(s.size(a), s.size(b))
		case 3: // the most first
			c = cmp.Compare(len(b.names()), len(a.names()))
		case 4:
			x, _ := a.terms()
			y, _ := b.terms()
			c = cmp.Compare(x, y)
		case 5:
			c = cmp.Compare(state(a), state(b))
		}
		name := cmp.Compare(strings.ToLower(a.Name), strings.ToLower(b.Name))
		if by == -1 {
			return -name
		}
		if by < 0 {
			c = -c
		}
		return cmp.Or(c, name)
	})
	return
}

func (s *service) lookAt(id string) {
	if s.byID(id).ID != id {
		return
	}
	if id != s.look {
		s.dlText = ""
	}
	s.look, s.open, s.sure = id, true, false
}

func (s *service) useModel(m model) {
	if !s.has(m) || m.bad != "" {
		return
	}
	if m.raw {
		s.look, s.dlBusy, s.sure, s.dlText, s.dlProg = m.ID, true, false, "Converting it for this MPC", 0
		s.background(s.doConvert)
		return
	}
	if m.ID != s.used {
		s.used = m.ID
	}
	s.keepChoice()
	if s.phase == "model" {
		s.settle()
	}
	s.again()
}

// discard removes the model on show, in two presses. A download that was broken off goes too.
func (s *service) discard(what string) {
	m := s.looked()
	if what != "delete" {
		s.sure = what == "remove"
		return
	}
	if !s.sure {
		return
	}
	s.sure = false
	p := m.path(s.home(m))
	l := []string{p, p + ".part", p + ".gen1", p + ".new"}
	if m.own {
		l = append(l, namesFile(p))
	}
	for _, p := range l {
		if err := os.Remove(p); err != nil && !os.IsNotExist(err) {
			s.dlText = err.Error()
			return
		}
	}
	if m.own {
		s.open = false
		s.findOwn()
	}
	if m.ID == s.used {
		s.pickInstalled()
	}
}

// pickInstalled falls back to a model that is there when the one in use isn't.
func (s *service) pickInstalled() {
	if !s.ready(s.model()) {
		for _, m := range s.models {
			if s.ready(m) {
				s.used = m.ID
				break
			}
		}
	}
	if s.phase != "work" {
		s.settle()
	}
}

func (s *service) loadModels() {
	s.loadSettings()
	s.findOwn()
	s.chosen()
	s.look = s.used
	s.had = s.shelves()
}

func (s *service) keepChoice() {
	what := s.used
	if m := s.model(); m.own { // by its file's name: its id is another one after a change
		what = "own:" + m.Local
	}
	writeAtomic(filepath.Join(s.modelDir(), "in-use"), what)
}

// chosen goes back to the model the user picked, or to another one that is here.
func (s *service) chosen() {
	b, _ := os.ReadFile(filepath.Join(s.modelDir(), "in-use"))
	s.used = string(b)
	for _, m := range s.owned {
		if "own:"+m.Local == s.used {
			s.used = m.ID
		}
	}
	s.used = s.model().ID // nothing chosen yet, or something that is no longer listed: the default
	s.pickInstalled()
}

// checkDrives looks for models again when a drive was plugged in or pulled out, or the user put one there.
func (s *service) checkDrives() {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.cancel != nil {
		return
	}
	now := s.shelves()
	if s.findOwn() || !slices.Equal(now, s.had) {
		s.had = now
		s.chosen()
		s.publish()
	}
}

// size is what the list says: the room an installed model takes, or how much there is to download. On a Gen1 MPC the two differ.
func (s *service) size(m model) int64 {
	if s.has(m) {
		return m.kept()
	}
	return m.Size
}

func mb(n int64) string {
	if n >= 1e9 {
		return fmt.Sprintf("%.1f GB", float64(n)/1e9)
	}
	return fmt.Sprintf("%d MB", (n+5e5)/1e6)
}

// disk tells how many models there are, and, where downloads go, how much room they take, broken-off downloads
// included, and how much is left.
func (s *service) disk() (n int, used, free int64) {
	at, snap := s.store(), s.snap
	if snap == nil {
		snap = s.takeSnapshot()
	}
	for p, size := range snap.size {
		if s.place(p) == s.place(at) {
			used += size
		}
		if strings.HasSuffix(p, ".gguf") {
			n++
		}
	}
	var fs syscall.Statfs_t
	if syscall.Statfs(filepath.Dir(at), &fs) == nil {
		free = int64(fs.Bavail) * int64(fs.Bsize)
	}
	return
}

// action is what the details page offers for a model.
func (s *service) action(m model) string {
	have := s.has(m)
	switch {
	case s.dlBusy:
		return "busy"
	case s.sure:
		return "sure"
	case have && m.ID == s.used:
		return "used"
	case have:
		return "installed"
	case s.broken(m):
		return "part"
	}
	return "none"
}

// button is what the list says about a model, what a touch there does, and how it looks: 1 selected, 2 and 3 buttons, 4 busy.
func (s *service) button(m model) (text, does string, look int) {
	switch {
	case m.bad != "":
		return "Can't use", "", 0
	case s.dlBusy && m.ID == s.look:
		return fmt.Sprintf("%.0f%%", s.dlProg*100), "", 4
	case s.has(m) && m.ID == s.used:
		return "Selected", "", 1
	case s.has(m):
		return "Select", "use " + m.ID, 2
	case s.dlText != "" && m.ID == s.look:
		return "Try again", "get " + m.ID, 3
	case s.broken(m):
		return "Resume", "get " + m.ID, 3
	}
	return "Get", "get " + m.ID, 3
}

// terms puts a licence into words: short for the list, and what to watch out for.
func (m model) terms() (short, note string) {
	switch {
	case strings.HasPrefix(m.Licence, "non-commercial"):
		return "Non-commercial", "Not for music you sell"
	case m.own:
		return "Unknown", "You added this one: check with whoever made it"
	case m.Licence == "none stated":
		return "None stated", "Ask the author before you release music made with it"
	}
	return m.Licence, "An open license"
}

func (s *service) putModels(put func(k, v string), o *strings.Builder) {
	n, used, free := s.disk()
	inUse := "None"
	if s.has(s.model()) {
		inUse = s.model().Name
	}
	put("suse", inUse)
	put("scount", fmt.Sprint(n))
	put("sused", mb(used))
	put("sfree", mb(free))
	put("store", s.place(s.store()))

	m, act := s.looked(), "hidden"
	view := "list"
	if s.open {
		view, act = "detail", s.action(m)
	} else if s.dlBusy {
		act = "loading" // the list has a bar for it too
	} else if s.dlText != "" {
		act = "failed" // and says what went wrong
	}
	put("mview", view)
	text := s.dlText
	if text == "" {
		text = map[string]string{"sure": "Remove this model?", "part": "Download not finished"}[act]
		if act == "none" && m.Eight > 0 {
			text = "Needs " + mb(m.room()) + " free"
		}
		if act == "installed" {
			text = m.bad
		}
	}
	put("dltext", text)
	put("dlprogress", fmt.Sprintf("%.3f", s.dlProg))
	put("act", act)
	short, note := m.terms()
	put("dname", m.Name)
	put("dabout", m.About)
	put("dstems", strings.Join(m.names(), ", "))
	if size := s.size(m); size > 0 {
		text := mb(size)
		if size != m.kept() {
			text += " download, " + mb(m.kept()) + " converted"
		}
		put("dsize", text)
	}
	where := s.place(s.home(m))
	if !s.has(m) {
		where = "Will download to " + where
	}
	put("dstore", where)
	put("dlicence", short)
	put("dnote", note)
	by := m.By
	if by == "" {
		by = "Unknown"
	}
	put("dby", by)
	link := "huggingface.co/" + m.Repo
	if m.own {
		link = "None"
	}
	put("dlink", link)

	put("group", fmt.Sprint(s.group+1))
	for _, m := range s.listed() {
		size, stems := "", ""
		if m.Size > 0 {
			size = mb(s.size(m))
			if m.bad == "" {
				stems = fmt.Sprint(len(m.names()))
			}
			if s.size(m) != m.kept() { // the download, and what is kept of it
				size = strings.TrimSuffix(size, " MB") + "/" + mb(m.kept())
			}
		}
		short, _ := m.terms()
		state, does, look := s.button(m)
		about := m.About
		if s.has(m) {
			about += " · " + s.place(s.home(m))
		}
		row(o, "model", state == "Selected", "open "+m.ID, m.Name, size, stems, short, state, does, fmt.Sprint(look), about)
	}

	title, names, off := s.model().Name, s.model().shown(), s.off()
	if len(s.model().wanted(off)) == len(names) {
		off = nil
	}
	if s.mode == unpooling {
		title, names = "Files on drives stay", nil
	}
	if s.mode == merging {
		title, names, off = "The originals stay", nil, nil
		for _, n := range s.picks {
			i := slices.IndexFunc(s.pool, func(p poolSample) bool { return p.name == n })
			if i >= 0 {
				names = append(names, s.pool[i].stem)
			}
		}
	}
	put("umodel", title)
	for i := 0; i < maxStems; i++ {
		name, on := "", "0"
		if i < len(names) {
			name = names[i]
			if !off[name] {
				on = "1"
			}
		}
		put(fmt.Sprintf("opt%d", i+1), name)
		put(fmt.Sprintf("opt%d_on", i+1), on)
		put(fmt.Sprintf("opt%d_icon", i+1), fmt.Sprint(iconOf(name)))
	}
}
