use std::fs::File;
use std::os::unix::fs::FileExt;
pub struct Iso { f: Option<File>, pub files: Vec<(String, u32, u32)>, host: Vec<(u32, std::path::PathBuf, u32)> }
impl Iso {
    pub fn open(path: &str) -> std::io::Result<Iso> { Iso::from_file(File::open(path)?) }
    pub fn from_file(f: File) -> std::io::Result<Iso> {
        let mut iso = Iso { f: Some(f), files: vec![], host: vec![] };
        let mut pvd = [0u8; 2048];
        iso.read_sectors(16, &mut pvd)?;
        let root_lsn = u32::from_le_bytes(pvd[158..162].try_into().unwrap());
        let root_len = u32::from_le_bytes(pvd[166..170].try_into().unwrap());
        iso.walk(root_lsn, root_len, String::new())?;
        Ok(iso)
    }
    pub fn read_sectors(&self, lsn: u32, buf: &mut [u8]) -> std::io::Result<()> { self.f.as_ref().unwrap().read_exact_at(buf, lsn as u64 * 2048) }
    fn walk(&mut self, lsn: u32, len: u32, prefix: String) -> std::io::Result<()> {
        let mut d = vec![0u8; ((len + 2047) / 2048 * 2048) as usize];
        self.read_sectors(lsn, &mut d)?;
        let mut o = 0usize;
        while o < len as usize {
            let l = d[o] as usize;
            if l == 0 { o = (o / 2048 + 1) * 2048; continue; }
            let flags = d[o + 25]; let nl = d[o + 32] as usize;
            let name = String::from_utf8_lossy(&d[o + 33..o + 33 + nl]).to_string();
            let el = u32::from_le_bytes(d[o + 2..o + 6].try_into().unwrap());
            let sz = u32::from_le_bytes(d[o + 10..o + 14].try_into().unwrap());
            if !(nl == 1 && (d[o + 33] == 0 || d[o + 33] == 1)) {
                let clean = name.split(';').next().unwrap().to_string();
                if flags & 2 != 0 { self.walk(el, sz, format!("{}{}/", prefix, clean))?; } else { self.files.push((format!("{}{}", prefix, clean).to_uppercase(), el, sz)); }
            }
            o += l;
        }
        Ok(())
    }
    pub fn find(&self, name: &str) -> Option<(u32, u32)> {
        let n = name.trim_start_matches("cdrom0:").trim_start_matches('\\').trim_start_matches('/').replace('\\', "/").to_uppercase();
        let n = n.split(';').next().unwrap().to_string();
        self.files.iter().find(|f| f.0 == n).map(|f| (f.1, f.2))
    }
}
impl Iso {
    pub fn read_at(&self, off: u64, buf: &mut [u8]) -> usize {
        if self.f.is_none() { for (base, p, sz) in &self.host { let b = *base as u64 * 2048; if off >= b && off < b + *sz as u64 { if let Ok(f) = File::open(p) { let mut n = 0; while n < buf.len() { match f.read_at(&mut buf[n..], off - b + n as u64) { Ok(0) | Err(_) => break, Ok(k) => n += k } } return n; } } } return 0; }
        let f = self.f.as_ref().unwrap(); let mut n = 0; while n < buf.len() { match f.read_at(&mut buf[n..], off + n as u64) { Ok(0) | Err(_) => break, Ok(k) => n += k } } n }
    pub fn read_file(&self, name: &str) -> Option<Vec<u8>> {
        let (lsn, sz) = self.find(name)?; let mut v = vec![0u8; sz as usize];
        if self.read_at(lsn as u64 * 2048, &mut v) != v.len() { return None; } Some(v)
    }
}
impl Iso {
    /// Directory-backed fake disc (desktop testing): every file in `dir` becomes a root file.
    pub fn open_dir(dir: &str) -> std::io::Result<Iso> {
        let mut iso = Iso { f: None, files: vec![], host: vec![] }; let mut lsn = 100u32;
        fn walk(iso: &mut Iso, lsn: &mut u32, root: &std::path::Path, rel: &str) { if let Ok(rd) = std::fs::read_dir(root) { for e in rd.flatten() { let p = e.path(); let nm = e.file_name().to_string_lossy().to_uppercase();
            if let Ok(m) = std::fs::metadata(&p) { if m.is_dir() { walk(iso, lsn, &p, &format!("{}{}/", rel, nm)); } else { let sz = m.len() as u32; iso.files.push((format!("{}{}", rel, nm), *lsn, sz)); iso.host.push((*lsn, p, sz)); *lsn += (sz + 2047) / 2048 + 1; } } } } }
        walk(&mut iso, &mut lsn, std::path::Path::new(dir), ""); Ok(iso)
    }
}
