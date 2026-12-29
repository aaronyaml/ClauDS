# An always-on bridge for a small Linux server. See docs/ANYWHERE.md.
FROM node:22-bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends python3 python3-venv git ripgrep espeak-ng ca-certificates && rm -rf /var/lib/apt/lists/* \
 && npm install -g @anthropic-ai/claude-code && python3 -m venv /opt/py && /opt/py/bin/pip install --no-cache-dir pillow faster-whisper
COPY clauds_bridge.py qrcodegen.py /app/
RUN mkdir -p /data/projects && chown -R node /data
USER node
ENV CLAUDS_HOME=/data/clauds CLAUDS_PROJECTS=/data/projects CLAUDE_CONFIG_DIR=/data/claude HF_HOME=/data/models
VOLUME /data
EXPOSE 4747
CMD ["/opt/py/bin/python", "/app/clauds_bridge.py"]
