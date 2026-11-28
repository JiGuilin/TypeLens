/* Single source of truth for the product version.
 *
 * Bump the numbers here only, then rebuild. typelens.rc includes this file to
 * fill the VERSIONINFO block, and the installer scripts read the version back
 * from the built typelens.exe, so nothing else hardcodes it.
 *
 * Keep the layout simple: rc.exe's preprocessor is picky about include guards
 * and trailing comments on directives, so this header has none.
 */

#define TYPELENS_VERSION_MAJOR 3
#define TYPELENS_VERSION_MINOR 0
#define TYPELENS_VERSION_PATCH 0
#define TYPELENS_VERSION_BUILD 0

#define TYPELENS_VERSION_STRING "3.0.0"
