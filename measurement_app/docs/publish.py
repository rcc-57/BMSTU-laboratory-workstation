"""Build the offline manual and the source archive."""
import base64
import html
import os
import re
import sys
import zipfile
from pathlib import Path

from bs4 import BeautifulSoup, NavigableString
from markdown_it import MarkdownIt
from playwright.sync_api import sync_playwright
from docx import Document
from docx.shared import Mm, Pt, RGBColor
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.opc.constants import RELATIONSHIP_TYPE as RT

app = Path(__file__).resolve().parents[1]
root = app.parent
output, glfw = (Path(arg).resolve() for arg in sys.argv[1:])
chapters = {
    'START_HERE': 'Быстрый запуск',
    'GUI': 'Графический интерфейс',
    'LAB_GUIDE': 'Эксплуатация стенда',
    'ALGORITHM': 'Алгоритм',
    'LIBRARIES': 'Библиотеки',
    'INSTRUMENT_FUNCTIONS': 'Справочник функций',
    'README_how_to_start': 'Сборка и диагностика',
    next(app.glob("AKIP*.md")).stem: 'Приложение · листинг C',
}
if set(chapters) != {p.stem for p in app.glob('*.md')}:
    raise ValueError("Update the document order to include every Markdown file")
parser = MarkdownIt('commonmark', {'html':False}).enable('table')
sections = {}
for key in chapters:
    src = (output / (key+'.md')).read_text(encoding="utf-8-sig")
    soup = BeautifulSoup(parser.render(src), "html.parser")
    for a in soup.find_all('a'):
        target = a['href'].partition('#')[0]
        if target.endswith('.md') and Path(target).stem in chapters:
            a['href']='#'+Path(target).stem
        elif not a['href'].startswith(('http://','https://')):
            a.unwrap()
    for i, sub in enumerate(soup.find_all(['h2','h3'])):
        sub['id'] = key + '-' + str(i)
    for tab in soup.find_all('table'):
        if len(tab.find_all('th')) > 3:
            tab['class']='wide'
    for pic in soup.find_all('img'):
        pic.parent['class'] = 'figure'
        pic['src']='data:image/png;base64,'+base64.b64encode((output/pic['src']).read_bytes()).decode('ascii')
    sections[key]=soup

def create_html():
    css=(app/'docs/print.css').read_text(encoding='utf-8')
    parts=['<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">',
           '<title>Лабораторный стенд · руководство по эксплуатации и технический справочник</title><style>',css,'</style>',
           '<body><nav><b>Лабораторный стенд</b>']
    for i,(key,title) in enumerate(chapters.items(),1):
        parts.append(f'<a href="#{key}">{i:02}　{title}</a>')
    parts.append('</nav><main>')
    for i,(key,soup) in enumerate(sections.items(),1):
        parts.append(f'<section id="{key}"><div class="eyebrow">{i:02}　 /　 {chapters[key]}</div>')
        parts.append(str(soup))
        parts.append('</section>')
    parts.append('</main></body></html>')
    (output/'Manual.html').write_text(''.join(parts),encoding='utf-8')

def create_pdf():
    edge = Path(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)"))/'Microsoft/Edge/Application/msedge.exe'
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=str(edge), headless=True)
        page = browser.new_page()
        page.goto((output/'Manual.html').as_uri())
        page.evaluate('document.fonts.ready')
        assert page.locator("img").count() == 6
        assert page.evaluate('Array.from(document.images).every(i => i.complete && i.naturalWidth)')
        assert page.evaluate("Array.from(document.querySelectorAll('a[href^=\"#\"]')).every(a => document.getElementById(a.hash.slice(1)))")
        assert page.evaluate("document.documentElement.scrollWidth <= window.innerWidth")
        footer = '<div style="width:100%;margin:0 16mm;font:10px Arial;color:#455f76;display:flex;justify-content:space-between"><span>ЛАБОРАТОРНЫЙ СТЕНД　 /　 РУКОВОДСТВО И СПРАВОЧНИК</span><span class="pageNumber"></span></div>'
        page.pdf(path=str(output/'Manual.pdf'),format='A4',print_background=True,display_header_footer=True,
                 header_template='<span></span>',footer_template=footer,outline=True,tagged=True,
                 margin={'top':'16mm','bottom':'18mm','left':'16mm','right':'16mm'})
        browser.close()

def element(kind, **attrs):
    node=OxmlElement('w:'+kind)
    for k,v in attrs.items():
        node.set(qn('w:'+k),str(v))
    return node

def inline(p,node,mono=False,strong=False,em=False,tight=False):
    if isinstance(node,NavigableString):
        run=p.add_run(str(node))
        if mono:
            run.font.name='Consolas'
            run.font.size=Pt(9 if tight else 10)
            run.font.color.rgb=RGBColor.from_string('135479')
        if strong:
            run.bold=True
            run.font.color.rgb=RGBColor.from_string('115E62')
        if em:
            run.italic=True
        return
    if node.name == 'img':
        import io
        p.add_run().add_picture(io.BytesIO(base64.b64decode(node['src'].split(',',1)[1])),width=Mm(173))
        p.paragraph_format.keep_together=True
    elif node.name=='a':
        link=element("hyperlink")
        target=node["href"]
        if target.startswith('#'):
            link.set(qn('w:anchor'),target[1:].replace('-','_'))
        else:
            link.set(qn('r:id'),p.part.relate_to(target,RT.HYPERLINK,is_external=True))
        run=p.add_run(node.get_text())
        run.font.color.rgb=RGBColor.from_string('12678C')
        run.underline=True
        link.append(run._r)
        p._p.append(link)
    else:
        for c in node.children:
            inline(p,c,mono or node.name=='code',strong or node.name=='strong',em or node.name=='em',tight)

def word_table(doc,node):
    rows=node.find_all('tr')
    cols=len(rows[0].find_all(['th','td']))
    table=doc.add_table(rows=0,cols=cols)
    table.autofit=False
    table.style='Table Grid'
    widths={2:[63,113],3:[41,51,84],7:[26,17,21,20,18,18,56]}.get(cols,[176/cols]*cols)
    for col,w in zip(table.columns,widths):
        col.width=Mm(w)
    borders=element('tblBorders')
    for edge in ['top','left','bottom','right','insideH','insideV']:
        borders.append(element(edge,val='single',sz='4',color='C5D8E0'))
    table._tbl.tblPr.append(borders)
    for i,tr in enumerate(rows):
        row=table.add_row()
        prop=row._tr.get_or_add_trPr()
        prop.append(element('cantSplit'))
        if i==0:
            prop.append(element('tblHeader'))
        for j,(cell,td) in enumerate(zip(row.cells,tr.find_all(['td','th']))):
            cell.width=Mm(widths[j])
            bg='17465C' if i==0 else 'F0F6F8' if i%2 else 'FFFFFF'
            cell._tc.get_or_add_tcPr().append(element('shd',fill=bg))
            para=cell.paragraphs[0]
            para.paragraph_format.space_before=Pt(3)
            para.paragraph_format.space_after=Pt(3)
            para.paragraph_format.line_spacing=1.07
            inline(para,td,tight=True)
            for run in para.runs:
                if not run.font.size:
                    run.font.size=Pt(9.5)
                if i==0:
                    run.bold=True
                    run.font.color.rgb=RGBColor.from_string('FFFFFF')
    doc.add_paragraph().paragraph_format.space_after=Pt(0)

def create_docx():
    doc=Document()
    doc.core_properties.title='Лабораторный стенд · руководство по эксплуатации и технический справочник'
    doc.core_properties.author=''
    doc.core_properties.last_modified_by=''
    doc.core_properties.comments=''
    sec=doc.sections[0]
    sec.page_width,sec.page_height=Mm(210),Mm(297)
    sec.left_margin,sec.right_margin=Mm(17),Mm(17)
    sec.top_margin,sec.bottom_margin=Mm(20),Mm(19)
    for key,sz,color in [('Normal',11,'233D51'),('Heading 1',23,'10354C'),('Heading 2',16,'126663'),('Heading 3',13,'17465C')]:
        f=doc.styles[key].font
        f.name='Calibri'
        f.size=Pt(sz)
        f.color.rgb=RGBColor.from_string(color)
    head=sec.header.paragraphs[0]
    head.add_run('ЛАБОРАТОРНЫЙ СТЕНД     /     РУКОВОДСТВО И СПРАВОЧНИК').font.size=Pt(8)
    foot=sec.footer.paragraphs[0]
    foot.alignment=2
    foot._p.append(element('fldSimple',instr='PAGE'))
    for i,(key,section) in enumerate(sections.items(),1):
        lead=doc.add_paragraph()
        lead.paragraph_format.page_break_before=i>1
        lead.paragraph_format.keep_with_next=True
        lead.add_run(f'{i:02}    /    {chapters[key].upper()}').bold=True
        for node in section.find_all(recursive=False):
            if node.name in ('h1','h2','h3'):
                p=doc.add_heading(node.get_text(),int(node.name[1]))
                if node.name=='h1':
                    p._p.insert(1,element('bookmarkStart',id=i,name=key.replace('-','_')))
                    p._p.append(element('bookmarkEnd',id=i))
            elif node.name=='p':
                inline(doc.add_paragraph(),node)
            elif node.name in ('ul','ol'):
                for j,li in enumerate(node.find_all('li',recursive=False),int(node.get('start',1))):
                    p=doc.add_paragraph()
                    p.paragraph_format.left_indent=Mm(6)
                    p.paragraph_format.first_line_indent=Mm(-6)
                    p.add_run(f'{j}.  ' if node.name=='ol' else '•   ').bold=True
                    inline(p,li)
            elif node.name=='table':
                word_table(doc,node)
            elif node.name=='pre':
                for line in node.get_text().splitlines():
                    p=doc.add_paragraph()
                    p.paragraph_format.space_after=Pt(0)
                    p.paragraph_format.line_spacing=1
                    run=p.add_run(line)
                    run.font.name='Consolas'
                    run.font.size=Pt(8)
            else:
                raise ValueError(str(node)[:100])
    doc.save(output/'Manual.docx')

def sources():
    with zipfile.ZipFile(output/'Source.zip','w',zipfile.ZIP_DEFLATED,compresslevel=7) as z:
        def add(f,name):
            z.write(f,name)
        for f in app.rglob('*'):
            if f.is_file() and f.suffix.lower() in {'.c','.h','.md','.ps1','.cmd','.py','.png','.txt','.css'}:
                add(f,f.relative_to(root))
        for name in ('LICENSE','cimgui.cpp','cimgui.h','cimgui_impl.h','cimconfig.h'):
            add(root/name,name)
        for f in (root/'imgui').iterdir():
            if f.is_file() and f.suffix in ('.h','.cpp','.txt'):
                add(f,f.relative_to(root))
        for mask in ['imgui_impl_glfw.*','imgui_impl_opengl3*']:
            for f in (root/'imgui/backends').glob(mask):
                add(f,f.relative_to(root))
        for f in glfw.rglob('*'):
            rel=f.relative_to(glfw)
            if f.is_file() and (rel.parts[0] in ('include','CMake','src','deps') or
                                f.name in ['CMakeLists.txt','LICENSE.md','README.md']):
                add(f,Path('deps/glfw')/rel)

create_html()
create_pdf()
create_docx()
sources()
