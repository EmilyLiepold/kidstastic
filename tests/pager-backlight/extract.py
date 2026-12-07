from pathlib import Path
import re
import sys

source = Path(sys.argv[1]).read_text()
match = re.search(r"^class PagerBacklightOutput\n\{\n.*?^\};", source, re.MULTILINE | re.DOTALL)
if not match:
    sys.exit("Could not find the production Pager backlight output adapter")
print(match.group())
