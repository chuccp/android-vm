package javax.xml.transform;

import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.util.HashMap;
import java.util.Properties;
import javax.xml.parsers.DocumentBuilderFactory;
import javax.xml.transform.dom.DOMResult;
import javax.xml.transform.dom.DOMSource;
import javax.xml.transform.stream.StreamResult;
import javax.xml.transform.stream.StreamSource;
import org.w3c.dom.Document;
import org.w3c.dom.NamedNodeMap;
import org.w3c.dom.Node;
import org.w3c.dom.NodeList;
import org.xml.sax.InputSource;

/** Minimal identity transformer (DOM/stream source to DOM/stream result). */
final class SimpleTransformerFactory extends TransformerFactory {
    private URIResolver uriResolver;
    private ErrorListener errorListener;

    public Transformer newTransformer(Source source) throws TransformerConfigurationException {
        return newTransformer();
    }

    public Transformer newTransformer() throws TransformerConfigurationException {
        return new SimpleTransformer();
    }

    public Templates newTemplates(Source source) throws TransformerConfigurationException {
        throw new TransformerConfigurationException("templates are not supported");
    }

    public Source getAssociatedStylesheet(Source source, String media, String title, String charset)
            throws TransformerConfigurationException {
        return null;
    }

    public void setURIResolver(URIResolver resolver) { uriResolver = resolver; }
    public URIResolver getURIResolver() { return uriResolver; }
    public void setFeature(String name, boolean value) throws TransformerConfigurationException {
        throw new TransformerConfigurationException("unsupported feature: " + name);
    }
    public boolean getFeature(String name) { return false; }
    public void setAttribute(String name, Object value) { }
    public Object getAttribute(String name) { return null; }
    public void setErrorListener(ErrorListener listener) { errorListener = listener; }
    public ErrorListener getErrorListener() { return errorListener; }

    private static final class SimpleTransformer extends Transformer {
        private final Properties outputProperties = new Properties();
        private final HashMap<String, Object> parameters = new HashMap<String, Object>();
        private URIResolver uriResolver;
        private ErrorListener errorListener;
        private Properties properties;

        public void transform(Source xmlSource, Result outputTarget) throws TransformerException {
            try {
                Node node = sourceToNode(xmlSource);
                if (outputTarget instanceof DOMResult) {
                    ((DOMResult) outputTarget).setNode(node);
                    return;
                }
                Writer writer = null;
                OutputStream out = null;
                if (outputTarget instanceof StreamResult) {
                    StreamResult sr = (StreamResult) outputTarget;
                    writer = sr.getWriter();
                    out = sr.getOutputStream();
                    if (writer == null && out == null && sr.getSystemId() != null) {
                        out = new FileOutputStream(stripFilePrefix(sr.getSystemId()));
                    }
                }
                if (writer == null) {
                    if (out == null) throw new TransformerException("unsupported result");
                    writer = new OutputStreamWriter(out, "UTF-8");
                }
                serialize(node, writer);
                writer.flush();
            } catch (TransformerException e) {
                throw e;
            } catch (Throwable t) {
                throw new TransformerException(t);
            }
        }

        private static String stripFilePrefix(String id) {
            if (id.startsWith("file:")) {
                try {
                    return new java.net.URI(id).getPath();
                } catch (Throwable ignored) {
                }
            }
            return id;
        }

        private static Node sourceToNode(Source source) throws Exception {
            if (source instanceof DOMSource) {
                return ((DOMSource) source).getNode();
            }
            if (source instanceof StreamSource) {
                StreamSource ss = (StreamSource) source;
                InputSource is;
                if (ss.getReader() != null) is = new InputSource(ss.getReader());
                else if (ss.getInputStream() != null) is = new InputSource(ss.getInputStream());
                else is = new InputSource(ss.getSystemId());
                Document doc = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(is);
                return doc.getDocumentElement();
            }
            throw new TransformerException("unsupported source");
        }

        private static void serialize(Node node, Writer out) throws IOException {
            if (node == null) return;
            short type = node.getNodeType();
            if (type == Node.DOCUMENT_NODE || type == Node.DOCUMENT_FRAGMENT_NODE) {
                NodeList children = node.getChildNodes();
                for (int i = 0; i < children.getLength(); i++) serialize(children.item(i), out);
            } else if (type == Node.ELEMENT_NODE) {
                out.write('<');
                out.write(node.getNodeName());
                NamedNodeMap attrs = node.getAttributes();
                if (attrs != null) {
                    for (int i = 0; i < attrs.getLength(); i++) {
                        Node a = attrs.item(i);
                        out.write(' ');
                        out.write(a.getNodeName());
                        out.write("=\"");
                        escape(a.getNodeValue(), out, true);
                        out.write('"');
                    }
                }
                NodeList children = node.getChildNodes();
                if (children == null || children.getLength() == 0) {
                    out.write("/>");
                } else {
                    out.write('>');
                    for (int i = 0; i < children.getLength(); i++) serialize(children.item(i), out);
                    out.write("</");
                    out.write(node.getNodeName());
                    out.write('>');
                }
            } else if (type == Node.TEXT_NODE || type == Node.CDATA_SECTION_NODE) {
                escape(node.getNodeValue(), out, false);
            } else if (type == Node.COMMENT_NODE) {
                out.write("<!--");
                out.write(node.getNodeValue() == null ? "" : node.getNodeValue());
                out.write("-->");
            } else if (node.getNodeValue() != null) {
                out.write(node.getNodeValue());
            }
        }

        private static void escape(String s, Writer out, boolean attr) throws IOException {
            if (s == null) return;
            for (int i = 0; i < s.length(); i++) {
                char c = s.charAt(i);
                if (c == '&') out.write("&amp;");
                else if (c == '<') out.write("&lt;");
                else if (c == '>') out.write("&gt;");
                else if (attr && c == '"') out.write("&quot;");
                else out.write(c);
            }
        }

        public void setParameter(String name, Object value) { parameters.put(name, value); }
        public Object getParameter(String name) { return parameters.get(name); }
        public void clearParameters() { parameters.clear(); }
        public void setURIResolver(URIResolver resolver) { uriResolver = resolver; }
        public URIResolver getURIResolver() { return uriResolver; }
        public void setOutputProperties(Properties oformat) {
            properties = oformat != null ? (Properties) oformat.clone() : null;
        }
        public void setOutputProperty(String name, String value) throws IllegalArgumentException {
            outputProperties.setProperty(name, value);
        }
        public Properties getOutputProperties() {
            Properties p = new Properties();
            p.putAll(outputProperties);
            return p;
        }
        public String getOutputProperty(String name) throws IllegalArgumentException {
            return outputProperties.getProperty(name);
        }
        public void setErrorListener(ErrorListener listener) { errorListener = listener; }
        public ErrorListener getErrorListener() { return errorListener; }
    }
}
