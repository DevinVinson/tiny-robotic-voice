from pathlib import Path
import csv,statistics as st
for path in sorted(Path(__file__).parent.rglob('*.csv')):
 if path.name.startswith("cases"):continue
 rows=[r for r in csv.DictReader(path.open()) if r['pass']!='0']
 if len(rows)!=20:continue
 print(path.parent.name,path.stem,*[round(st.median([float(r['ms']) for r in rows if r['phrase']==str(i)])) for i in range(4)],round(st.median(float(r['ms']) for r in rows)),round(sum(float(r['ms']) for r in rows)/1000/sum(float(r['seconds']) for r in rows),3))
