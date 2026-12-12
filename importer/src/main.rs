// SPDX-License-Identifier: GPL-3.0-or-later
//! dormer-import: converts OneNote notebooks into Dormer's open format (docs/FORMAT.md).
//!
//!     dormer-import <notebook.onetoc2 | section.one | package.onepkg | folder> --out <dir>
//!
//! Writes one notebook folder into <dir> and prints a JSON summary on stdout. Parsing is done by
//! onenote_parser (msiemens/onenote.rs), which implements Microsoft's published [MS-ONESTORE]/[MS-ONE] specs.
//! Nothing here touches OneNote itself.

use onenote_parser::Parser;
use onenote_parser::contents::{
    Content, EmbeddedFile, Image, Ink, List, Outline, OutlineElement, OutlineItem, ParagraphStyling, RichText, Table,
};
use onenote_parser::page::{Page, PageContent};
use onenote_parser::section::{Section, SectionEntry};
use serde_json::{Map, Value, json};
use sha2::{Digest, Sha256};
use std::error::Error;
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use typed_path::TypedPath;

type Res<T> = Result<T, Box<dyn Error>>;

const HALF_INCH: f32 = 48.0; // OneNote layout unit -> px at 96 dpi
const INK_UNIT: f32 = 96.0 / 2540.0; // ink unit (0.01 mm) -> px
const TOP: f32 = 130.0; // first content row, below Dormer's page title
const MIN_LEFT: f32 = 24.0;
const GAP: f32 = 10.0;

// ---------------------------------------------------------------- small helpers

const CROCKFORD: &[u8; 32] = b"0123456789ABCDEFGHJKMNPQRSTVWXYZ";

fn ulid(ms: u64) -> String {
    let mut s = String::with_capacity(26);
    for i in (0..10).rev() {
        s.push(CROCKFORD[((ms >> (5 * i)) & 31) as usize] as char);
    }
    let mut r = [0u8; 16];
    let _ = getrandom::fill(&mut r);
    for b in r {
        s.push(CROCKFORD[(b & 31) as usize] as char);
    }
    s
}

fn now_ms() -> u64 {
    std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_millis() as u64).unwrap_or(0)
}

fn iso_from_ms(ms: u64) -> String {
    let t = time::UtcDateTime::from_unix_timestamp_nanos(ms as i128 * 1_000_000).unwrap_or(time::UtcDateTime::UNIX_EPOCH);
    format!(
        "{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}Z",
        t.year(),
        t.month() as u8,
        t.day(),
        t.hour(),
        t.minute(),
        t.second(),
        t.millisecond()
    )
}

/// OneNote times can be unset (1601); fall back to "now" for anything before 1990.
fn ms_of(t: time::UtcDateTime) -> u64 {
    let ms = t.unix_timestamp_nanos() / 1_000_000;
    if ms < 631_152_000_000 { now_ms() } else { ms as u64 }
}

/// Same rules as Storage::sanitize in the app.
fn sanitize(name: &str, fallback: &str) -> String {
    let replaced: String =
        name.chars().map(|c| if "<>:\"/\\|?*~".contains(c) || (c as u32) < 0x20 { ' ' } else { c }).collect();
    let mut s = replaced.split_whitespace().collect::<Vec<_>>().join(" ");
    while s.ends_with('.') || s.ends_with(' ') {
        s.pop();
    }
    while s.starts_with('.') || s.starts_with('_') {
        s.remove(0);
    }
    if s.chars().count() > 60 {
        s = s.chars().take(60).collect::<String>().trim().to_string();
    }
    if s.is_empty() || ["CON", "PRN", "AUX", "NUL"].contains(&s.to_uppercase().as_str()) {
        return fallback.to_string();
    }
    s
}

fn unique_dir(parent: &Path, base: &str) -> PathBuf {
    let mut p = parent.join(base);
    let mut n = 2;
    while p.exists() {
        p = parent.join(format!("{base} {n}"));
        n += 1;
    }
    p
}

fn write_json(path: &Path, v: &Value) -> Res<()> {
    let mut buf = Vec::new();
    let fmt = serde_json::ser::PrettyFormatter::with_indent(b"    ");
    let mut ser = serde_json::Serializer::with_formatter(&mut buf, fmt);
    serde::Serialize::serialize(v, &mut ser)?;
    buf.push(b'\n');
    fs::write(path, buf)?;
    Ok(())
}

fn r1(v: f32) -> f64 {
    ((v as f64) * 10.0).round() / 10.0
}

fn hex(r: u8, g: u8, b: u8) -> String {
    format!("#{r:02x}{g:02x}{b:02x}")
}

/// Content-addressed like Storage::storeAsset: _assets/<first 20 hex of sha256>.<ext>
fn store_asset(nb: &Path, data: &[u8], ext: &str) -> Res<String> {
    let digest = Sha256::digest(data);
    let h: String = digest.iter().take(10).map(|b| format!("{b:02x}")).collect();
    let mut e: String = ext.trim_start_matches('.').to_lowercase().chars().filter(|c| c.is_ascii_alphanumeric()).collect();
    if e == "jpeg" {
        e = "jpg".into();
    }
    let rel = if e.is_empty() { format!("_assets/{h}") } else { format!("_assets/{h}.{e}") };
    fs::create_dir_all(nb.join("_assets"))?;
    let abs = nb.join(&rel);
    if !abs.exists() {
        fs::write(&abs, data)?;
    }
    Ok(rel)
}

fn md_escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for c in s.chars() {
        if "\\*_[]`<>".contains(c) {
            out.push('\\');
        }
        out.push(c);
    }
    out
}

/// Escape characters that would turn a plain paragraph into a heading, quote or list.
fn escape_line_start(s: String) -> String {
    let t = s.trim_start();
    let first = t.chars().next();
    let numbered = {
        let digits: String = t.chars().take_while(|c| c.is_ascii_digit()).collect();
        !digits.is_empty() && t[digits.len()..].starts_with(['.', ')'])
    };
    if matches!(first, Some('#' | '-' | '+' | '|')) || numbered {
        format!("\\{t}")
    } else {
        t.to_string()
    }
}

// ---------------------------------------------------------------- statistics

#[derive(Default)]
struct Stats {
    sections: u32,
    groups: u32,
    pages: u32,
    text: u32,
    images: u32,
    tables: u32,
    strokes: u32,
    attachments: u32,
    unknown: u32,
    warnings: Vec<String>,
}

// ---------------------------------------------------------------- rich text -> Markdown

fn rich_units(rt: &RichText) -> (Vec<u16>, Vec<Option<&ParagraphStyling>>) {
    let text: Vec<u16> = rt.text().encode_utf16().collect();
    let n = text.len();
    let mut styles: Vec<Option<&ParagraphStyling>> = vec![None; n];
    let idx = rt.text_run_indices();
    let mut start = 0usize;
    for (i, f) in rt.text_run_formatting().iter().enumerate() {
        let end = idx.get(i).map(|&e| e as usize).unwrap_or(n).min(n);
        for s in styles.iter_mut().take(end).skip(start) {
            *s = Some(f);
        }
        start = end.max(start);
    }
    (text, styles)
}

fn clean(s: &str) -> String {
    s.replace('\r', "").replace('\u{b}', "\n")
}

/// Visible text only (hidden hyperlink markers removed).
fn rich_plain(rt: &RichText) -> String {
    let (text, styles) = rich_units(rt);
    let vis: Vec<u16> = text.iter().zip(&styles).filter(|(_, s)| !s.is_some_and(|s| s.hidden())).map(|(c, _)| *c).collect();
    clean(&String::from_utf16_lossy(&vis))
}

fn wrap_marker(s: &str, m: &str) -> String {
    // emphasis can't start or end with whitespace in Markdown: keep spaces outside the markers
    let lead = s.len() - s.trim_start().len();
    let trail = s.len() - s.trim_end().len();
    let core = s.trim();
    if core.is_empty() {
        return s.to_string();
    }
    format!("{}{m}{core}{m}{}", &s[..lead], &s[s.len() - trail..])
}

fn rich_md(rt: &RichText) -> String {
    let (text, styles) = rich_units(rt);
    let n = text.len();
    let links = rt.hyperlinks();
    let mut link_at: Vec<Option<usize>> = vec![None; n];
    for (li, l) in links.iter().enumerate() {
        for k in (l.start() as usize)..(l.end() as usize).min(n) {
            link_at[k] = Some(li);
        }
    }
    let key = |k: usize| {
        let s = styles[k];
        (
            s.is_some_and(|s| s.bold()),
            s.is_some_and(|s| s.italic()),
            s.is_some_and(|s| s.strikethrough()),
            link_at[k],
        )
    };
    let mut out = String::new();
    let mut k = 0;
    while k < n {
        if styles[k].is_some_and(|s| s.hidden()) {
            k += 1;
            continue;
        }
        let kk = key(k);
        let mut e = k;
        while e < n && !styles[e].is_some_and(|s| s.hidden()) && key(e) == kk {
            e += 1;
        }
        let raw = clean(&String::from_utf16_lossy(&text[k..e]));
        let mut seg = md_escape(&raw);
        if kk.2 {
            seg = wrap_marker(&seg, "~~");
        }
        if kk.1 {
            seg = wrap_marker(&seg, "*");
        }
        if kk.0 {
            seg = wrap_marker(&seg, "**");
        }
        if let Some(li) = kk.3 {
            let url = links[li].target().replace(' ', "%20").replace('(', "%28").replace(')', "%29");
            seg = format!("[{seg}]({url})");
        }
        out.push_str(&seg);
        k = e;
    }
    // soft line breaks inside a paragraph
    out.replace('\n', "  \n")
}

// ---------------------------------------------------------------- page building

struct PageOut {
    nb: PathBuf,
    objects: Vec<Map<String, Value>>,
    strokes: Vec<Map<String, Value>>,
    z: i64,
    t0: u64,
}

impl PageOut {
    fn id(&mut self) -> String {
        self.t0 += 1;
        ulid(self.t0)
    }
    fn push(&mut self, kind: &str, x: f32, y: f32, mut extra: Map<String, Value>) {
        self.z += 1;
        extra.insert("id".into(), json!(self.id()));
        extra.insert("type".into(), json!(kind));
        extra.insert("x".into(), json!(x));
        extra.insert("y".into(), json!(y));
        extra.insert("z".into(), json!(self.z));
        self.objects.push(extra);
    }
}

/// One outline (OneNote's "note container") flows top to bottom. Text gathers into one Markdown box;
/// tables, pictures and ink break the flow and become their own objects below it.
struct Flow {
    x: f32,
    y: f32,
    w: f32,
    lines: Vec<(String, bool)>, // (markdown, is list item)
}

impl Flow {
    fn estimate_height(&self) -> f32 {
        let width = if self.w > 0.0 { self.w } else { 420.0 };
        let mut h = 12.0;
        for (i, (l, list)) in self.lines.iter().enumerate() {
            let heading = l.starts_with('#');
            let chars = l.chars().count().max(1) as f32;
            let rows = (chars * 7.5 / width).ceil().max(1.0) + l.matches("  \n").count() as f32;
            h += rows * if heading { 30.0 } else { 21.0 };
            if i > 0 && !(*list && self.lines[i - 1].1) {
                h += 10.0;
            }
        }
        h
    }

    fn flush(&mut self, p: &mut PageOut, st: &mut Stats) {
        if self.lines.iter().all(|(l, _)| l.trim().is_empty()) {
            self.lines.clear();
            return;
        }
        let mut md = String::new();
        for (i, (l, list)) in self.lines.iter().enumerate() {
            if i > 0 {
                md.push_str(if *list && self.lines[i - 1].1 { "\n" } else { "\n\n" });
            }
            md.push_str(l);
        }
        let md = md.trim_end().to_string();
        let h = self.estimate_height();
        let mut o = Map::new();
        o.insert("w".into(), json!(r1(self.w)));
        o.insert("md".into(), json!(md));
        p.push("text", self.x, self.y, o);
        st.text += 1;
        self.y += h + GAP;
        self.lines.clear();
    }
}

struct Importer {
    st: Stats,
}

impl Importer {
    // ---- paragraphs ----
    fn paragraph(&mut self, flow: &mut Flow, rt: &RichText, list: Option<&List>, depth: usize) {
        let body = rich_md(rt);
        let plain = rich_plain(rt);
        // to-do tags (any checkbox-shaped tag) become task items
        let mut task: Option<bool> = None;
        let mut mark = String::new();
        for tag in rt.note_tags() {
            let shape = tag.definition().map(|d| format!("{:?}", d.shape())).unwrap_or_default();
            if shape.contains("CheckBox") {
                task = Some(tag.item_status().completed());
            } else if shape.contains("Star") {
                mark.push_str("⭐ ");
            } else if shape.contains("Question") {
                mark.push_str("❓ ");
            } else if shape.contains("Exclamation") {
                mark.push_str("❗ ");
            }
        }
        let style = rt.paragraph_style().style_id().unwrap_or("");
        // 4 spaces nest under both "- " and "1. " items
        let indent = "    ".repeat(depth.saturating_sub(1).min(6));
        let line = if let Some(done) = task {
            format!("{indent}- [{}] {mark}{body}", if done { 'x' } else { ' ' })
        } else if let Some(l) = list {
            let numbered = l.list_format().contains(&'\u{fffd}');
            format!("{indent}{}{mark}{body}", if numbered { "1. " } else { "- " })
        } else if let Some(level) = style.strip_prefix('h').and_then(|n| n.parse::<usize>().ok()).filter(|n| (1..=6).contains(n)) {
            format!("{} {mark}{}", "#".repeat(level), body.trim())
        } else if style == "quote" || style == "cite" {
            format!("> {mark}{body}")
        } else if style == "code" {
            format!("`{}`", plain.replace('`', "'"))
        } else {
            escape_line_start(format!("{mark}{body}"))
        };
        let is_list = task.is_some() || list.is_some();
        if line.trim().is_empty() && !is_list {
            // an empty paragraph: only keep one as a spacer
            if flow.lines.last().is_some_and(|(l, _)| !l.is_empty()) {
                flow.lines.push((String::new(), false));
            }
            return;
        }
        if flow.lines.last().is_some_and(|(l, _)| l.is_empty()) {
            flow.lines.pop(); // Markdown already separates paragraphs
        }
        flow.lines.push((line, is_list));
    }

    // ---- outline tree ----
    fn outline(&mut self, p: &mut PageOut, o: &Outline) {
        let mut flow = Flow {
            x: o.offset_horizontal().unwrap_or(0.0) * HALF_INCH,
            y: o.offset_vertical().unwrap_or(0.0) * HALF_INCH,
            w: o.layout_max_width().map(|w| w * HALF_INCH).filter(|w| *w >= 96.0).unwrap_or(0.0),
            lines: vec![],
        };
        self.items(p, &mut flow, o.items(), 0);
        flow.flush(p, &mut self.st);
    }

    fn items(&mut self, p: &mut PageOut, flow: &mut Flow, items: &[OutlineItem], depth: usize) {
        for item in items {
            match item {
                OutlineItem::Element(e) => self.element(p, flow, e, depth),
                OutlineItem::Group(g) => self.items(p, flow, g.outlines(), depth + 1),
            }
        }
    }

    fn element(&mut self, p: &mut PageOut, flow: &mut Flow, e: &OutlineElement, depth: usize) {
        let list = e.list_contents().first();
        for (i, c) in e.contents().iter().enumerate() {
            match c {
                Content::RichText(rt) => self.paragraph(flow, rt, if i == 0 { list } else { None }, depth),
                Content::Table(t) => {
                    flow.flush(p, &mut self.st);
                    let h = self.table(p, t, flow.x, flow.y);
                    flow.y += h + GAP;
                }
                Content::Image(img) => {
                    flow.flush(p, &mut self.st);
                    if let Some((_, h)) = self.image(p, img, flow.x, flow.y) {
                        flow.y += h + GAP;
                    }
                }
                Content::Ink(ink) => {
                    flow.flush(p, &mut self.st);
                    let h = self.ink(p, ink, flow.x, flow.y, true);
                    flow.y += h + GAP;
                }
                Content::EmbeddedFile(f) => {
                    if let Some(line) = self.attachment(p, f) {
                        flow.lines.push((line, false));
                    }
                }
                Content::Unknown => self.st.unknown += 1,
            }
        }
        self.items(p, flow, e.children(), depth + 1);
    }

    // ---- tables ----
    fn cell_text(elements: &[OutlineElement]) -> String {
        let mut parts = vec![];
        for e in elements {
            for c in e.contents() {
                if let Content::RichText(rt) = c {
                    parts.push(rich_plain(rt));
                }
            }
            let kids: Vec<OutlineElement> = e.children().iter().filter_map(|k| k.element().cloned()).collect();
            let t = Self::cell_text(&kids);
            if !t.is_empty() {
                parts.push(t);
            }
        }
        parts.join("\n").trim().to_string()
    }

    fn table(&mut self, p: &mut PageOut, t: &Table, x: f32, y: f32) -> f32 {
        let ncols = (t.cols() as usize).max(t.contents().iter().map(|r| r.contents().len()).max().unwrap_or(1)).max(1);
        let mut rows: Vec<Vec<String>> = vec![];
        for r in t.contents() {
            let mut row: Vec<String> = r.contents().iter().map(|c| Self::cell_text(c.contents())).collect();
            row.resize(ncols, String::new());
            rows.push(row);
        }
        if rows.is_empty() {
            return 0.0;
        }
        let cols: Vec<f64> = (0..ncols)
            .map(|i| t.col_widths().get(i).map(|w| r1((w * HALF_INCH).clamp(48.0, 480.0))).unwrap_or(120.0))
            .collect();
        let lines: usize = rows.iter().map(|r| r.iter().map(|c| c.lines().count().max(1)).max().unwrap_or(1)).sum();
        let mut o = Map::new();
        o.insert("w".into(), json!(r1(cols.iter().sum::<f64>() as f32)));
        o.insert("cols".into(), json!(cols));
        o.insert("rows".into(), json!(rows));
        p.push("table", x, y, o);
        self.st.tables += 1;
        lines as f32 * 22.0 + 10.0
    }

    // ---- pictures ----
    fn image(&mut self, p: &mut PageOut, img: &Image, x: f32, y: f32) -> Option<(f32, f32)> {
        let mut data = vec![];
        let ok = img.read().map(|mut r| r.read_to_end(&mut data).is_ok()).unwrap_or(false);
        if !ok || data.is_empty() {
            self.st.warnings.push("a picture's data is not in the file (OneDrive placeholder?), skipped".into());
            return None;
        }
        let ext = img
            .extension()
            .map(|e| e.to_string())
            .or_else(|| {
                imagesize::image_type(&data).ok().map(|t| match t {
                    imagesize::ImageType::Png => "png".into(),
                    imagesize::ImageType::Jpeg => "jpg".into(),
                    imagesize::ImageType::Gif => "gif".into(),
                    imagesize::ImageType::Bmp => "bmp".into(),
                    imagesize::ImageType::Tiff => "tiff".into(),
                    imagesize::ImageType::Webp => "webp".into(),
                    _ => "bin".into(),
                })
            })
            .unwrap_or_else(|| "png".into());
        let src = match store_asset(&p.nb, &data, &ext) {
            Ok(s) => s,
            Err(e) => {
                self.st.warnings.push(format!("could not store a picture: {e}"));
                return None;
            }
        };
        let natural = imagesize::blob_size(&data).ok().map(|s| (s.width as f32, s.height as f32));
        let pw = img.picture_width().or(img.layout_max_width()).map(|v| v * HALF_INCH);
        let ph = img.picture_height().or(img.layout_max_height()).map(|v| v * HALF_INCH);
        let (w, h) = match (pw, ph, natural) {
            (Some(w), Some(h), _) => (w, h),
            (Some(w), None, Some((nw, nh))) => (w, w * nh / nw.max(1.0)),
            (None, Some(h), Some((nw, nh))) => (h * nw / nh.max(1.0), h),
            (_, _, Some((nw, nh))) => {
                let s = (600.0 / nw.max(1.0)).min(1.0);
                (nw * s, nh * s)
            }
            _ => (300.0, 200.0),
        };
        let mut o = Map::new();
        o.insert("w".into(), json!(r1(w)));
        o.insert("h".into(), json!(r1(h)));
        o.insert("src".into(), json!(src));
        if let Some((nw, nh)) = natural {
            o.insert("natural".into(), json!([nw as i64, nh as i64]));
        }
        // OneNote's own text recognition of the picture: Dormer's search indexes "ocr"
        if let Some(t) = img.text().map(str::trim).filter(|t| !t.is_empty()) {
            o.insert("ocr".into(), json!(t));
        }
        if let Some(t) = img.alt_text().map(str::trim).filter(|t| !t.is_empty()) {
            o.insert("alt".into(), json!(t));
        }
        if img.is_background() {
            o.insert("background".into(), json!(true));
        }
        p.push("image", x, y, o);
        self.st.images += 1;
        Some((w, h))
    }

    // ---- attachments: stored as assets, linked from a text box ----
    fn attachment(&mut self, p: &mut PageOut, f: &EmbeddedFile) -> Option<String> {
        let mut data = vec![];
        if f.read().read_to_end(&mut data).is_err() || data.is_empty() {
            self.st.warnings.push(format!("attachment “{}” has no data in the file, skipped", f.filename()));
            return None;
        }
        let ext = Path::new(f.filename()).extension().and_then(|e| e.to_str()).unwrap_or("");
        let src = store_asset(&p.nb, &data, ext).ok()?;
        self.st.attachments += 1;
        Some(format!("📎 [{}]({})", md_escape(f.filename()), src))
    }

    // ---- ink ----
    /// Adds the strokes of `ink` placed at (x, y) (if `flow`) or at the ink's own page offset. Returns its height.
    fn ink(&mut self, p: &mut PageOut, ink: &Ink, x: f32, y: f32, flow: bool) -> f32 {
        let (ox, oy) = if flow {
            (x, y)
        } else {
            (x + ink.offset_horizontal().unwrap_or(0.0) * HALF_INCH, y + ink.offset_vertical().unwrap_or(0.0) * HALF_INCH)
        };
        // Strokes are in page-independent ink space; in a flowing outline we anchor their top-left at (ox, oy).
        let mut minx = f32::MAX;
        let mut miny = f32::MAX;
        let mut maxy = f32::MIN;
        let mut all = vec![];
        collect_strokes(ink, &mut all);
        for s in &all {
            for pt in s.absolute_path() {
                minx = minx.min(pt.x());
                miny = miny.min(pt.y());
                maxy = maxy.max(pt.y());
            }
        }
        if all.is_empty() || minx == f32::MAX {
            return 0.0;
        }
        let (bx, by) = if flow { (minx, miny) } else { (0.0, 0.0) };
        for s in all {
            let path = s.absolute_path();
            if path.is_empty() {
                continue;
            }
            let mut pts = Vec::with_capacity(path.len() * 4);
            for (i, pt) in path.iter().enumerate() {
                pts.push(json!(r1(ox + (pt.x() - bx) * INK_UNIT)));
                pts.push(json!(r1(oy + (pt.y() - by) * INK_UNIT)));
                pts.push(json!(1.0));
                pts.push(json!(i * 8));
            }
            let color = s.color().map(|c| hex((c & 0xff) as u8, ((c >> 8) & 0xff) as u8, ((c >> 16) & 0xff) as u8));
            let highlighter = s.transparency().is_some_and(|t| t < 255);
            let width = (s.width().max(s.height()) * INK_UNIT).clamp(0.5, if highlighter { 40.0 } else { 12.0 });
            let mut m = Map::new();
            m.insert("id".into(), json!(p.id()));
            m.insert("tool".into(), json!(if highlighter { "highlighter" } else { "pen" }));
            m.insert("color".into(), json!(color.unwrap_or_else(|| "#202020".into())));
            m.insert("width".into(), json!(r1(width)));
            m.insert("pts".into(), Value::Array(pts));
            p.strokes.push(m);
            self.st.strokes += 1;
        }
        if flow { (maxy - miny) * INK_UNIT } else { 0.0 }
    }

    // ---- pages / sections / notebooks ----
    fn page(&mut self, nb: &Path, sdir: &Path, page: &Page, parent: Option<&str>) -> Res<String> {
        let created = ms_of(page.created_time());
        let modified = ms_of(page.updated_time()).max(created);
        let id = ulid(created);
        let title = page.title_text().map(|t| clean(t).split_whitespace().collect::<Vec<_>>().join(" ")).filter(|t| !t.is_empty());
        let title = title.unwrap_or_else(|| "Untitled page".into());
        let mut p = PageOut { nb: nb.to_path_buf(), objects: vec![], strokes: vec![], z: 0, t0: created };
        for c in page.contents() {
            match c {
                PageContent::Outline(o) => self.outline(&mut p, o),
                PageContent::Image(img) => {
                    let (x, y) = (
                        img.offset_horizontal().unwrap_or(0.0) * HALF_INCH,
                        img.offset_vertical().unwrap_or(0.0) * HALF_INCH,
                    );
                    self.image(&mut p, img, x, y);
                }
                PageContent::EmbeddedFile(f) => {
                    let (x, y) =
                        (f.offset_horizontal().unwrap_or(0.0) * HALF_INCH, f.offset_vertical().unwrap_or(0.0) * HALF_INCH);
                    if let Some(line) = self.attachment(&mut p, f) {
                        let mut o = Map::new();
                        o.insert("w".into(), json!(0));
                        o.insert("md".into(), json!(line));
                        p.push("text", x, y, o);
                        self.st.text += 1;
                    }
                }
                PageContent::Ink(ink) => {
                    self.ink(&mut p, ink, 0.0, 0.0, false);
                }
                PageContent::Unknown => self.st.unknown += 1,
            }
        }
        // OneNote puts content right under its own title; move everything below Dormer's title, keep the layout.
        let mut minx = f32::MAX;
        let mut miny = f32::MAX;
        for o in &p.objects {
            minx = minx.min(o["x"].as_f64().unwrap_or(0.0) as f32);
            miny = miny.min(o["y"].as_f64().unwrap_or(0.0) as f32);
        }
        for s in &p.strokes {
            if let Some(Value::Array(pts)) = s.get("pts") {
                for c in pts.chunks(4) {
                    minx = minx.min(c[0].as_f64().unwrap_or(0.0) as f32);
                    miny = miny.min(c[1].as_f64().unwrap_or(0.0) as f32);
                }
            }
        }
        let dx = if minx == f32::MAX { 0.0 } else { (MIN_LEFT - minx).max(0.0) };
        let dy = if miny == f32::MAX { 0.0 } else { TOP - miny };
        for o in &mut p.objects {
            let x = o["x"].as_f64().unwrap_or(0.0) as f32 + dx;
            let y = o["y"].as_f64().unwrap_or(0.0) as f32 + dy;
            o.insert("x".into(), json!(r1(x)));
            o.insert("y".into(), json!(r1(y)));
        }
        let mut ink_lines = String::new();
        for s in &mut p.strokes {
            if let Some(Value::Array(pts)) = s.get_mut("pts") {
                for (i, v) in pts.iter_mut().enumerate() {
                    let d = match i % 4 { 0 => dx, 1 => dy, _ => continue };
                    *v = json!(r1(v.as_f64().unwrap_or(0.0) as f32 + d));
                }
            }
            ink_lines.push_str(&serde_json::to_string(&Value::Object(s.clone()))?);
            ink_lines.push('\n');
        }
        let mut obj = Map::new();
        obj.insert("format".into(), json!("dormer-page/1"));
        obj.insert("id".into(), json!(id));
        obj.insert("title".into(), json!(title));
        obj.insert("created".into(), json!(iso_from_ms(created)));
        obj.insert("modified".into(), json!(iso_from_ms(modified)));
        obj.insert("parent".into(), parent.map(|s| json!(s)).unwrap_or(Value::Null));
        obj.insert("objects".into(), Value::Array(p.objects.into_iter().map(Value::Object).collect()));
        if let Some(a) = page.author() {
            obj.insert("imported".into(), json!({ "from": "onenote", "author": a }));
        } else {
            obj.insert("imported".into(), json!({ "from": "onenote" }));
        }
        let base = format!("{}~{}", sanitize(&title, "Untitled page"), id[id.len() - 8..].to_lowercase());
        write_json(&sdir.join(format!("{base}.page.json")), &Value::Object(obj))?;
        if !ink_lines.is_empty() {
            fs::write(sdir.join(format!("{base}.ink.jsonl")), ink_lines)?;
        }
        self.st.pages += 1;
        Ok(id)
    }

    fn section(&mut self, nb: &Path, parent: &Path, name: &str, s: &Section) -> Res<String> {
        let sdir = unique_dir(parent, &sanitize(name, "Section"));
        fs::create_dir_all(&sdir)?;
        let id = ulid(now_ms());
        let mut pages = vec![];
        let mut stack: Vec<(i32, String)> = vec![];
        for series in s.page_series() {
            for page in series.pages() {
                let level = page.level();
                while stack.last().is_some_and(|(l, _)| *l >= level) {
                    stack.pop();
                }
                let parent = stack.last().map(|(_, id)| id.clone());
                match self.page(nb, &sdir, page, parent.as_deref()) {
                    Ok(pid) => {
                        stack.push((level, pid.clone()));
                        pages.push(pid);
                    }
                    Err(e) => self.st.warnings.push(format!("{name}: a page could not be converted: {e}")),
                }
            }
        }
        for w in s.report().warnings() {
            self.st.warnings.push(format!("{name}: {}", w.message()));
        }
        let color = s.color().map(|c| hex(c.r(), c.g(), c.b())).unwrap_or_default();
        write_json(
            &sdir.join("section.json"),
            &json!({ "format": "dormer-section/1", "id": id, "name": name, "color": color,
                     "created": iso_from_ms(now_ms()), "pages": pages }),
        )?;
        self.st.sections += 1;
        Ok(id)
    }

    /// Writes sections into `dir` (the notebook or a group folder). OneNote section groups become Dormer section
    /// groups (a folder with group.json). `prefix` names sections found without a table of contents ("A › B").
    fn entries(&mut self, nb: &Path, dir: &Path, prefix: &str, entries: &[SectionEntry], ids: &mut Vec<String>) -> Res<()> {
        for e in entries {
            match e {
                SectionEntry::Section(s) => {
                    if s.display_name() == "OneNote_DeletedPages" {
                        continue;
                    }
                    ids.push(self.section(nb, dir, &format!("{prefix}{}", s.display_name()), s)?);
                }
                SectionEntry::SectionGroup(g) => {
                    if g.display_name() == "OneNote_RecycleBin" {
                        continue; // OneNote's recycle bin: deleted pages are not imported
                    }
                    let gdir = unique_dir(dir, &sanitize(g.display_name(), "Group"));
                    fs::create_dir_all(&gdir)?;
                    let mut inner = vec![];
                    self.entries(nb, &gdir, "", g.entries(), &mut inner)?;
                    let id = ulid(now_ms());
                    write_json(
                        &gdir.join("group.json"),
                        &json!({ "format": "dormer-group/1", "id": id, "name": g.display_name(), "color": "",
                                 "created": iso_from_ms(now_ms()), "sections": inner }),
                    )?;
                    self.st.groups += 1;
                    ids.push(id);
                }
            }
        }
        Ok(())
    }

    fn notebook(&mut self, out: &Path, name: &str, color: Option<String>, groups: &[(String, Vec<SectionEntry>)], source: &str) -> Res<PathBuf> {
        let dir = unique_dir(out, &sanitize(name, "Imported notebook"));
        fs::create_dir_all(&dir)?;
        let mut ids = vec![];
        // sections found by folder ("Group › Inner › ") go into real (nested) section groups
        let mut gmeta: Vec<(PathBuf, String, String, Vec<String>)> = vec![]; // dir, id, name, children
        for (prefix, entries) in groups {
            let mut parent_dir = dir.clone();
            let mut parent_idx: Option<usize> = None;
            for name in prefix.split(" › ").map(str::trim).filter(|s| !s.is_empty()) {
                let found = gmeta.iter().position(|g| g.0.parent() == Some(parent_dir.as_path()) && g.2 == name);
                let idx = match found {
                    Some(i) => i,
                    None => {
                        let gdir = unique_dir(&parent_dir, &sanitize(name, "Group"));
                        fs::create_dir_all(&gdir)?;
                        let id = ulid(now_ms());
                        match parent_idx {
                            Some(p) => gmeta[p].3.push(id.clone()),
                            None => ids.push(id.clone()),
                        }
                        gmeta.push((gdir, id, name.to_string(), vec![]));
                        self.st.groups += 1;
                        gmeta.len() - 1
                    }
                };
                parent_dir = gmeta[idx].0.clone();
                parent_idx = Some(idx);
            }
            let mut made = vec![];
            self.entries(&dir, &parent_dir, "", entries, &mut made)?;
            match parent_idx {
                Some(p) => gmeta[p].3.extend(made),
                None => ids.extend(made),
            }
        }
        for (gdir, id, name, children) in gmeta {
            write_json(
                &gdir.join("group.json"),
                &json!({ "format": "dormer-group/1", "id": id, "name": name, "color": "",
                         "created": iso_from_ms(now_ms()), "sections": children }),
            )?;
        }
        let now = iso_from_ms(now_ms());
        write_json(
            &dir.join("notebook.json"),
            &json!({ "format": "dormer-notebook/1", "id": ulid(now_ms()), "name": name,
                     "color": color.unwrap_or_default(), "created": now, "sections": ids,
                     "imported": { "from": "onenote", "source": source, "at": now } }),
        )?;
        Ok(dir)
    }
}

/// Fallback when no table of contents lists the sections: every .one file under `dir`, grouped by folder.
fn walk(parser: &Parser, dir: &Path, prefix: &str, out: &mut Vec<(String, Vec<SectionEntry>)>, warnings: &mut Vec<String>) -> Res<()> {
    let mut files = vec![];
    let mut dirs = vec![];
    for e in fs::read_dir(dir)? {
        let p = e?.path();
        if p.is_dir() {
            dirs.push(p);
        } else if p.extension().and_then(|e| e.to_str()).is_some_and(|e| e.eq_ignore_ascii_case("one")) {
            files.push(p);
        }
    }
    files.sort();
    dirs.sort();
    let mut sections = vec![];
    for f in files {
        match parser.parse_section(TypedPath::derive(f.to_str().ok_or("path is not valid UTF-8")?)) {
            Ok(s) => sections.push(SectionEntry::Section(s)),
            Err(e) => warnings.push(format!("{}: {e}", f.display())),
        }
    }
    if !sections.is_empty() {
        out.push((prefix.to_string(), sections));
    }
    for d in dirs {
        let name = d.file_name().and_then(|s| s.to_str()).unwrap_or("").to_string();
        if name == "OneNote_RecycleBin" || name.starts_with('.') {
            continue;
        }
        walk(parser, &d, &format!("{prefix}{name} › "), out, warnings)?;
    }
    Ok(())
}

/// Every section file under `dir` as ("Group › Section", path); recycle bin and hidden folders skipped.
fn section_files(dir: &Path, prefix: &str, out: &mut Vec<(String, PathBuf)>) {
    let Ok(rd) = fs::read_dir(dir) else { return };
    let mut paths: Vec<PathBuf> = rd.filter_map(|e| e.ok().map(|e| e.path())).collect();
    paths.sort();
    for p in &paths {
        if p.is_file() && p.extension().and_then(|e| e.to_str()).is_some_and(|e| e.eq_ignore_ascii_case("one")) {
            out.push((format!("{prefix}{}", file_stem(p)), p.clone()));
        }
    }
    for p in &paths {
        let name = p.file_name().and_then(|s| s.to_str()).unwrap_or("");
        // OneNote section-group folders carry their own .onetoc2; other folders are not part of the notebook
        let is_group = fs::read_dir(p).map(|rd| {
            rd.filter_map(|e| e.ok()).any(|e| e.path().extension().and_then(|x| x.to_str()).is_some_and(|x| x.eq_ignore_ascii_case("onetoc2")))
        });
        if p.is_dir() && name != "OneNote_RecycleBin" && !name.starts_with('.') && is_group.unwrap_or(false) {
            section_files(p, &format!("{prefix}{name} › "), out);
        }
    }
}

fn listed_ids(entries: &[SectionEntry], out: &mut std::collections::HashSet<onenote_parser::FileIdentity>) {
    for e in entries {
        match e {
            SectionEntry::Section(s) => {
                out.insert(s.file_identity());
            }
            SectionEntry::SectionGroup(g) => listed_ids(g.entries(), out),
        }
    }
}

/// A table of contents can be stale (sections added by sync, or a copied folder): import the sections it misses too.
/// Sections are matched by their file identity (the name shown in OneNote is stored inside the file).
fn add_unlisted(parser: &Parser, root: &Path, groups: &mut Vec<(String, Vec<SectionEntry>)>, warnings: &mut Vec<String>) {
    let mut listed = std::collections::HashSet::new();
    for (_, entries) in groups.iter() {
        listed_ids(entries, &mut listed);
    }
    let mut files = vec![];
    section_files(root, "", &mut files);
    for (name, path) in files {
        if name.ends_with("OneNote_DeletedPages") {
            continue;
        }
        let Some(p) = path.to_str() else { continue };
        match parser.parse_section(TypedPath::derive(p)) {
            Ok(s) if listed.contains(&s.file_identity()) => {}
            Ok(s) => {
                listed.insert(s.file_identity());
                let prefix = name.rsplit_once(" › ").map(|(g, _)| format!("{g} › ")).unwrap_or_default();
                // (turned into real section groups by Importer::notebook)
                groups.push((prefix, vec![SectionEntry::Section(s)]));
            }
            Err(e) => warnings.push(format!("{name}: {e}")),
        }
    }
}

fn file_stem(p: &Path) -> String {
    p.file_stem().and_then(|s| s.to_str()).unwrap_or("Imported notebook").to_string()
}

fn run(input: &Path, out: &Path) -> Res<Value> {
    let parser = Parser::new();
    let tp = |p: &Path| -> Res<String> { Ok(p.to_str().ok_or("path is not valid UTF-8")?.to_string()) };
    let mut imp = Importer { st: Stats::default() };
    fs::create_dir_all(out)?;
    let ext = input.extension().and_then(|e| e.to_str()).unwrap_or("").to_lowercase();
    let source = input.file_name().and_then(|s| s.to_str()).unwrap_or("").to_string();

    let (name, color, groups): (String, Option<String>, Vec<(String, Vec<SectionEntry>)>) = if input.is_dir() {
        let mut tocs = vec![];
        let mut ones = vec![];
        for e in fs::read_dir(input)? {
            let p = e?.path();
            match p.extension().and_then(|e| e.to_str()).map(str::to_lowercase).as_deref() {
                Some("onetoc2") => tocs.push(p),
                Some("one") => ones.push(p),
                _ => {}
            }
        }
        tocs.sort();
        ones.sort();
        let dir_name = input.file_name().and_then(|s| s.to_str()).unwrap_or("Imported notebook").to_string();
        // a folder can hold several tables of contents (renamed or stale copies): use the one listing the most
        let mut best: Option<onenote_parser::notebook::Notebook> = None;
        let mut first_err = None;
        for toc in &tocs {
            match parser.parse_notebook(TypedPath::derive(&tp(toc)?)) {
                Ok(nb) => {
                    if best.as_ref().is_none_or(|b| nb.entries().len() > b.entries().len()) {
                        best = Some(nb);
                    }
                }
                Err(e) => first_err = first_err.or(Some(e)),
            }
        }
        if best.is_none() && ones.is_empty() {
            if let Some(e) = first_err {
                return Err(e.into());
            }
        }
        if let Some(nb) = best.filter(|nb| !nb.entries().is_empty()) {
            (dir_name, nb.color().map(|c| hex(c.r(), c.g(), c.b())), vec![(String::new(), nb.entries().to_vec())])
        } else {
            let mut groups = vec![];
            walk(&parser, input, "", &mut groups, &mut imp.st.warnings)?;
            if groups.is_empty() {
                return Err("no OneNote sections (.one files) found in that folder".into());
            }
            (dir_name, None, groups)
        }
    } else {
        match ext.as_str() {
            "onetoc2" => {
                let nb = parser.parse_notebook(TypedPath::derive(&tp(input)?))?;
                let name = input.parent().and_then(|p| p.file_name()).and_then(|s| s.to_str()).unwrap_or("Imported notebook");
                (name.to_string(), nb.color().map(|c| hex(c.r(), c.g(), c.b())), vec![(String::new(), nb.entries().to_vec())])
            }
            "onepkg" => {
                let nb = parser.parse_package(TypedPath::derive(&tp(input)?))?;
                (file_stem(input), nb.color().map(|c| hex(c.r(), c.g(), c.b())), vec![(String::new(), nb.entries().to_vec())])
            }
            "one" => {
                let s = parser.parse_section(TypedPath::derive(&tp(input)?))?;
                (file_stem(input), None, vec![(String::new(), vec![SectionEntry::Section(s)])])
            }
            _ => return Err("expected a .onetoc2, .one or .onepkg file, or a notebook folder".into()),
        }
    };
    let mut groups = groups;
    if ext == "onetoc2" || input.is_dir() {
        let root = if input.is_dir() { input.to_path_buf() } else { input.parent().map(Path::to_path_buf).unwrap_or_default() };
        add_unlisted(&parser, &root, &mut groups, &mut imp.st.warnings);
    }
    let dir = imp.notebook(out, &name, color, &groups, &source)?;
    let st = imp.st;
    Ok(json!({
        "notebook": dir.to_string_lossy(), "name": name, "sections": st.sections, "groups": st.groups, "pages": st.pages,
        "textBoxes": st.text, "images": st.images, "tables": st.tables, "strokes": st.strokes,
        "attachments": st.attachments, "unsupported": st.unknown, "warnings": st.warnings,
    }))
}

fn collect_strokes<'a>(ink: &'a Ink, out: &mut Vec<&'a onenote_parser::contents::InkStroke>) {
    out.extend(ink.ink_strokes());
    for g in ink.child_groups() {
        collect_strokes(g, out);
    }
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let mut input = None;
    let mut out = None;
    let mut i = 0;
    while i < args.len() {
        match args[i].as_str() {
            "--out" | "-o" => {
                out = args.get(i + 1).cloned();
                i += 1;
            }
            "--help" | "-h" => {
                println!("usage: dormer-import <notebook.onetoc2 | section.one | package.onepkg | folder> --out <dir>");
                return;
            }
            "--version" => {
                println!("dormer-import {}", env!("CARGO_PKG_VERSION"));
                return;
            }
            a => input = Some(a.to_string()),
        }
        i += 1;
    }
    let (Some(input), Some(out)) = (input, out) else {
        eprintln!("usage: dormer-import <notebook.onetoc2 | section.one | package.onepkg | folder> --out <dir>");
        std::process::exit(2);
    };
    // the parser resolves sibling files from the notebook's folder: give it an absolute path
    let input = fs::canonicalize(&input).unwrap_or_else(|_| PathBuf::from(&input));
    match run(&input, Path::new(&out)) {
        Ok(summary) => println!("{summary}"),
        Err(e) => {
            println!("{}", json!({ "error": e.to_string() }));
            std::process::exit(1);
        }
    }
}
