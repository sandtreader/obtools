//==========================================================================
// ObTools::XMLMesh:Core: message.cc
//
// Implementation of XMLMesh message
//
// Copyright (c) 2003 Paul Clark.  All rights reserved
// This code comes with NO WARRANTY and is subject to licence agreement
//==========================================================================

#include "ot-xmlmesh.h"
#include "ot-log.h"
#include "ot-misc.h"
#include <sstream>
#include <vector>
#include <ctype.h>

namespace ObTools { namespace XMLMesh {

#define XMLMESH_ID_SIZE 16

//--------------------------------------------------------------------------
// Standard namespace
static const char *xmlmesh_namespace = "http://obtools.com/ns/xmlmesh";

//--------------------------------------------------------------------------
// Routing header and its source attribute, as named in the parsed XML
static const char *routing_header = "x:routing";
static const char *source_attr = "x:source";

//--------------------------------------------------------------------------
// Allocate an ID
// Actually, we just generate a very long random one - this should make it
// globally unique for correlation
static string _allocate_id()
{
  Misc::Random r;
  return r.generate_hex(XMLMESH_ID_SIZE);
}

//--------------------------------------------------------------------------
// Add routing header to the given SOAP message
static void _add_routing_header(SOAP::Message *soap,
                                const string& subject,
                                bool rsvp,
                                const string& ref)
{
  // Add routing header - role 'Next', must_understand, relay
  XML::Element& rh = soap->add_header("x:routing",
                                      SOAP::Header::ROLE_NEXT,
                                      true, true);

  // Add our routing parameters
  rh.set_attr("x:id", _allocate_id());
  rh.set_attr("x:subject", subject);
  if (rsvp) rh.set_attr_bool("x:rsvp", true);
  if (ref.size()) rh.set_attr("x:ref", ref);
}

//--------------------------------------------------------------------------
// Constructor from existing SOAP::Message for outgoing messages
// ID is manufactured here, and routing header added
// 'soap' is taken and will be disposed with message
Message::Message(const string& subject, SOAP::Message *soap,
                 bool rsvp, const string& ref)
{
  // Create a SOAP message with XMLMesh namespace
  soap_message = soap;
  soap->add_namespace("xmlns:x", xmlmesh_namespace);

  // Add routing header
  _add_routing_header(soap, subject, rsvp, ref);
}

//--------------------------------------------------------------------------
// Constructor from XML for outgoing messages
// ID is manufactured here
// Takes ownership of the XML::Element - make sure it's detached from the
// parser!
Message::Message(const string& subject, XML::Element *xml_content,
                 bool rsvp, const string& ref)
{
  // Create a SOAP message with XMLMesh namespace
  soap_message = new SOAP::Message();
  soap_message->add_namespace("xmlns:x", xmlmesh_namespace);

  // Add routing header
  _add_routing_header(soap_message, subject, rsvp, ref);

  // Add content body
  soap_message->add_body(xml_content);
}

//--------------------------------------------------------------------------
// Constructor from partial XML for outgoing messages
// ID is manufactured here
// Copies text of xml element and reparses it into body
Message::Message(const string& subject, const XML::Element& xml_content,
                 bool rsvp, const string& ref)
{
  // Create a SOAP message with XMLMesh namespace
  soap_message = new SOAP::Message();
  soap_message->add_namespace("xmlns:x", xmlmesh_namespace);

  // Add routing header
  _add_routing_header(soap_message, subject, rsvp, ref);

  // Manufacturer our own error stream since we're used multithreaded and
  // there's nothing long-lived here to provide a full Streams structure
  Log::Error error_log;

  // Parse content body
  XML::Parser parser(error_log);
  try
  {
    parser.read_from(xml_content.to_string());
    soap_message->add_body(parser.detach_root());
  }
  catch (const XML::ParseFailed&)
  {
    error_log << "XMLMesh Message creation: "
              << "can't reparse supplied element " << xml_content << endl;
  }
}

//--------------------------------------------------------------------------
// Constructor from partial XML text for outgoing messages
// ID is manufactured here
// body_text is the body text to be sent
Message::Message(const string& subject, const string& body_text,
                 bool rsvp, const string& ref)
{
  // Create a SOAP message with XMLMesh namespace
  soap_message = new SOAP::Message();
  soap_message->add_namespace("xmlns:x", xmlmesh_namespace);

  // Add routing header
  _add_routing_header(soap_message, subject, rsvp, ref);

  // Parse content body
  Log::Error error_log;
  XML::Parser parser(error_log);
  try
  {
    parser.read_from(body_text);
    XML::Element *root = parser.detach_root();
    if (root)
      soap_message->add_body(root);
    else
      error_log << "XMLMesh Message creation: No body XML found\n";
  }
  catch (const XML::ParseFailed&)
  {
    error_log << "XMLMesh Message creation: "
              << "can't parse supplied body text:\n"
              << body_text << endl;
  }
}

//--------------------------------------------------------------------------
// Constructor from XML <message> text for incoming messages
Message::Message(const string& message_text)
{
  textual_message = message_text;
  soap_message = 0;  // For now - will be created in get_xml if required
}

//--------------------------------------------------------------------------
// Get <message> text, but don't cache it
string Message::to_text() const
{
  if (textual_message.size()) return textual_message;

  // If XML exists, get the textual form
  if (soap_message) return soap_message->to_string();

  return "";
}

//--------------------------------------------------------------------------
// Get <message> text and cache it
string Message::get_text() const
{
  MT::Lock lock(cached_bits_mutex);
  if (!textual_message.size()) textual_message = to_text();

  return textual_message;
}

//--------------------------------------------------------------------------
// Get SOAP Message, still owned by Message, will be destroyed with it
// Check for validity with !
const SOAP::Message& Message::get_soap() const
{
  // If we've already got it, return immediately
  MT::Lock lock(cached_bits_mutex);
  if (soap_message) return *soap_message;

  // Create parser with fixed namespace in case someone's being clever
  // and using another prefix
  Log::Error error_log;
  SOAP::Parser parser(error_log);
  parser.fix_namespace(xmlmesh_namespace, "x");

  // Read SOAP message from parser
  soap_message = new SOAP::Message(textual_message, parser);
  if (!*soap_message)
  {
    error_log << "XMLMesh:: Can't parse incoming SOAP message\n";
    // Leave the dead XML here, otherwise we'll keep parsing it again
  }

  return *soap_message;
}

//--------------------------------------------------------------------------
// Get SOAP message for modification - clears textual copy if any
// SOAP is still owned by Message, will be destroyed with it
SOAP::Message& Message::get_modifiable_soap()
{
  // Make sure we have XML form available
  get_soap();

  // Delete the textual form
  textual_message = "";

  // Return message
  return *soap_message;
}

//--------------------------------------------------------------------------
// Get XML Body content, still owned by Message, will be destroyed with it
// Check for validity with !
XML::Element& Message::get_body() const
{
  get_soap();  // Ensure soap_message exists
  return soap_message->get_body();
}

//--------------------------------------------------------------------------
// Ditto, but specifying a particular element name
// Check for validity with !
XML::Element& Message::get_body(const string& name) const
{
  get_soap();  // Ensure soap_message exists
  return soap_message->get_body(name);
}

//--------------------------------------------------------------------------
// Get routing header of the message
const XML::Element& Message::get_routing_header() const
{
  const SOAP::Message& soap = get_soap();
  SOAP::Header h;
  if (soap.get_header(routing_header, h))
    return *h.content;
  else
    return XML::Element::none;
}

//--------------------------------------------------------------------------
// Get subject of a message
string Message::get_subject() const
{
  const XML::Element& routing = get_routing_header();
  return routing["x:subject"];
}

//--------------------------------------------------------------------------
// Get id of a message
string Message::get_id() const
{
  const XML::Element& routing = get_routing_header();
  return routing["x:id"];
}

//--------------------------------------------------------------------------
// Get whether the message requires a response
bool Message::get_rsvp() const
{
  const XML::Element& routing = get_routing_header();
  return routing.get_attr_bool("x:rsvp");
}

//--------------------------------------------------------------------------
// Get reference of a message
string Message::get_ref() const
{
  const XML::Element& routing = get_routing_header();
  return routing["x:ref"];
}

//==========================================================================
// Message source

//--------------------------------------------------------------------------
// Scanning of start tags in message text, to stamp the source into it in
// place.  Stricter than XML::Parser, but where it accepts text it must
// read it as the parser does - anything else must fail the scan
namespace {

// As XML::Parser
bool is_xml_space(char c)
{
  return c==' ' || c=='\t' || c=='\n' || c=='\r' || c=='\v' || c=='\f';
}

bool is_name_start(char c)
{
  return (isascii(c) && isalnum(c)) || c==':' || c=='_';
}

bool is_name_char(char c)
{
  return is_name_start(c) || c=='-' || c=='.';
}

void skip_space(const string& text, string::size_type& pos)
{
  while (pos < text.size() && is_xml_space(text[pos])) pos++;
}

// A start tag found in text
struct StartTag
{
  struct Attribute
  {
    string name;
    string::size_type start;  // Of the whitespace before it
    string::size_type end;    // After its closing quote
  };

  string name;
  vector<Attribute> attrs;
  string::size_type attrs_end{0};  // After the last attribute
  string::size_type end{0};        // After the closing >
  bool empty{false};               // Closed with />
};

// Scan a start tag at pos, moving pos past it
// Returns whether it is a valid start tag
bool scan_start_tag(const string& text, string::size_type& pos, StartTag& tag)
{
  auto p = pos;
  if (p >= text.size() || text[p++] != '<') return false;
  if (p >= text.size() || !is_name_start(text[p])) return false;
  const auto name_start = p;
  while (p < text.size() && is_name_char(text[p])) p++;
  tag.name = text.substr(name_start, p-name_start);

  for(;;)
  {
    // Whitespace, then / > or another attribute (which needs whitespace
    // before it)
    const auto space_start = p;
    skip_space(text, p);
    if (p >= text.size()) return false;

    if (text[p] == '>' || text[p] == '/')
    {
      tag.attrs_end = space_start;
      tag.empty = (text[p] == '/');
      if (tag.empty && (++p >= text.size() || text[p] != '>')) return false;
      tag.end = pos = p+1;
      return true;
    }

    if (p == space_start || !is_name_start(text[p])) return false;

    // Attribute name, optional whitespace, =, optional whitespace
    StartTag::Attribute attr;
    attr.start = space_start;
    const auto attr_name_start = p;
    while (p < text.size() && is_name_char(text[p])) p++;
    attr.name = text.substr(attr_name_start, p-attr_name_start);
    skip_space(text, p);
    if (p >= text.size() || text[p++] != '=') return false;
    skip_space(text, p);

    // Quoted value - character references can't contain quotes, so the
    // closing quote is the next one
    if (p >= text.size() || (text[p] != '"' && text[p] != '\'')) return false;
    const auto close = text.find(text[p], p+1);
    if (close == string::npos) return false;
    p = close+1;
    attr.end = p;
    tag.attrs.push_back(attr);
  }
}

// Try to stamp the source value into the message text, replacing any
// x:source in the routing header's start tag and keeping the rest as it
// is.  'routing' is the routing header parsed from this text.
// Only possible if, before the routing header, there is nothing but an
// optional BOM, whitespace and simple processing instructions, the start
// tags of the envelope and its first child, the header, and whitespace -
// so the routing header is the first child of the header - and its tag and
// attributes are named as in the parsed XML, so x:source in the text is
// x:source to the parser.  Returns whether done
bool stamp_text(string& text, const XML::Element& routing,
                const string& value)
{
  // Check the routing header is first in the header, first in the envelope
  const auto header = routing.parent;
  if (!header || header->children.empty()
      || header->children.front() != &routing)
    return false;
  const auto envelope = header->parent;
  if (!envelope || envelope->parent || envelope->children.empty()
      || envelope->children.front() != header)
    return false;

  // Skip BOM, whitespace and processing instructions without '?' inside
  // (the parser ends them at the first '?>', but not '??>')
  string::size_type pos = 0;
  if (!text.compare(0, 3, "\xEF\xBB\xBF")) pos = 3;
  for(;;)
  {
    skip_space(text, pos);
    if (text.compare(pos, 2, "<?")) break;
    const auto end = text.find('?', pos+2);
    if (end == string::npos || text.compare(end, 2, "?>")) return false;
    pos = end+2;
  }

  // Envelope and header start tags, with only whitespace after them
  StartTag envelope_tag, header_tag, routing_tag;
  if (!scan_start_tag(text, pos, envelope_tag) || envelope_tag.empty)
    return false;
  skip_space(text, pos);
  if (!scan_start_tag(text, pos, header_tag) || header_tag.empty)
    return false;
  skip_space(text, pos);

  // Routing header start tag, named as parsed
  const auto routing_start = pos;
  if (!scan_start_tag(text, pos, routing_tag)
      || routing_tag.name != routing.name)
    return false;

  // Attributes must be named as parsed - the parser rejects duplicates in
  // the text, so the same number, all found, means none were renamed
  if (routing_tag.attrs.size() != routing.attrs.size()) return false;
  for(const auto& attr: routing_tag.attrs)
    if (routing.attrs.find(attr.name) == routing.attrs.end()) return false;

  // Rebuild the start tag without any old source, with ours at the end
  string tag(text, routing_start, 1+routing_tag.name.size());
  for(const auto& attr: routing_tag.attrs)
    if (attr.name != source_attr)
      tag.append(text, attr.start, attr.end-attr.start);
  tag += string(" ") + source_attr + "=\"" + value + "\"";
  tag.append(text, routing_tag.attrs_end,
             routing_tag.end-routing_tag.attrs_end);

  text.replace(routing_start, routing_tag.end-routing_start, tag);
  return true;
}

// Read a decimal number of up to max_digits digits, not more than max
bool read_decimal(const string& s, string::size_type& pos,
                  unsigned max_digits, uint32_t max, uint32_t& n)
{
  const auto start = pos;
  n = 0;
  while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9'
         && pos-start < max_digits)
    n = n*10 + (s[pos++]-'0');
  return pos > start && n <= max;
}

// Parse a source host:port, strictly a dotted quad and decimal port (so it
// can never cause a name lookup)
Net::EndPoint parse_source(const string& s)
{
  string::size_type pos = 0;
  uint32_t address = 0;
  for(auto i=0; i<4; i++)
  {
    uint32_t byte;
    if (!read_decimal(s, pos, 3, 255, byte)) return Net::EndPoint();
    address = (address << 8) | byte;
    if (pos >= s.size() || s[pos++] != (i<3 ? '.' : ':'))
      return Net::EndPoint();
  }

  uint32_t port;
  if (!read_decimal(s, pos, 5, 65535, port) || pos != s.size())
    return Net::EndPoint();

  return Net::EndPoint(Net::IPAddress(address), static_cast<int>(port));
}

} // anonymous namespace

//--------------------------------------------------------------------------
// Set the source of a message
void Message::set_source(const Net::EndPoint& source)
{
  // Make sure we have the XML form
  const SOAP::Message& soap = get_soap();
  SOAP::Header h;
  if (!soap.get_header(routing_header, h)) return;

  // We own the message, so its routing header is ours to change
  XML::Element& routing = const_cast<XML::Element&>(*h.content);
  const string value = source.str();

  MT::Lock lock(cached_bits_mutex);
  const bool stamped = !textual_message.empty()
                       && stamp_text(textual_message, routing, value);

  // Replacing any old one
  routing.set_attr(source_attr, value);

  // If we couldn't stamp the text, regenerate it now rather than every
  // time the message is copied
  if (!stamped)
  {
    OBTOOLS_LOG_IF_DEBUG(
      if (!textual_message.empty())
      {
        Log::Debug log;
        log << "XMLMesh: Regenerating text of message "
            << routing.get_attr("x:id") << " to set its source\n";
      })
    textual_message = soap_message->to_string();
  }
}

//--------------------------------------------------------------------------
// Get source of a message
Net::EndPoint Message::get_source() const
{
  const XML::Element& routing = get_routing_header();
  return parse_source(routing.get_attr(source_attr));
}

//--------------------------------------------------------------------------
// Destructor - kills xml data if not detached
Message::~Message()
{
  if (soap_message) delete soap_message;
}

//--------------------------------------------------------------------------
// << operator to write Message to ostream
ostream& operator<<(ostream& s, const Message& m)
{
  s << m.to_text();
  return s;
}

}} // namespaces





