"""Set repository metadata before publishing the HACS repository."""
import argparse
import json
import re
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("repository", help="GitHub repository URL, e.g. https://github.com/myname/wifi-remote")
args = parser.parse_args()
match = re.fullmatch(r"https://github\.com/([A-Za-z0-9-]+)/([A-Za-z0-9_.-]+)/?", args.repository)
if not match:
    parser.error("Use a GitHub repository URL such as https://github.com/myname/wifi-remote")
owner, repo = match.groups()
url = f"https://github.com/{owner}/{repo}"
path = Path(__file__).parent / "custom_components/wifi_remote/manifest.json"
manifest = json.loads(path.read_text(encoding="utf-8-sig"))
manifest.update(codeowners=[f"@{owner}"], documentation=f"{url}#readme", issue_tracker=f"{url}/issues")
path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
print(f"Manifest bijgewerkt voor {url}")
