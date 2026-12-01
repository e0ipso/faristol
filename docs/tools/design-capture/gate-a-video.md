Drop into a console:

~~~sh
ddev druxh @bravo.ddev core-cli
~~~

Then load the video and set the MPX fields manually:

~~~php
use Drupal\media\Entity\Media;
$v = Media::load(11123129);
$v->field_mpx_entitlement_tag->target_id = 20238;
$v->field_mpx_gated_until_date = 1999999999;
$v->save();
~~~

Taxonomy terms:

| Tier | Term ID |
| --- | --- |
| OG | 20237 |
| Bestie | 20238 |
| Bravoholic | 20239 |
