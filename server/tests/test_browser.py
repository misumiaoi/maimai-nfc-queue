"""Run with RUN_BROWSER_TESTS=1 after installing Playwright Chromium."""
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import time
import urllib.request

import pytest

pytestmark = pytest.mark.skipif(os.getenv("RUN_BROWSER_TESTS") != "1", reason="browser QA opt-in")


def test_admin_workflow_desktop_and_mobile(tmp_path):
    from playwright.sync_api import sync_playwright, expect
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port = sock.getsockname()[1]
    env = {**os.environ,"MAIMAI_ADMIN_TOKEN":"browser-test-secret-1234",
           "MAIMAI_DEMO":"1","MAIMAI_SERIAL_PORT":"","MAIMAI_DB":str(tmp_path/"browser.db"),
           "MAIMAI_PORT":str(port)}
    process = subprocess.Popen([sys.executable,"-m","maimai_queue.app"],env=env)
    try:
        url = f"http://127.0.0.1:{port}"
        for _ in range(100):
            if process.poll() is not None:
                pytest.fail("server exited before browser test")
            try:
                urllib.request.urlopen(url,timeout=0.2)
                break
            except OSError:
                time.sleep(0.1)
        else:
            pytest.fail("server did not start")
        artifacts = Path("artifacts")
        artifacts.mkdir(exist_ok=True)
        with sync_playwright() as pw:
            browser = pw.chromium.launch()
            page = browser.new_page(viewport={"width":1440,"height":1000})
            errors = []
            page.on("pageerror",lambda error: errors.append(str(error)))
            page.goto(url)
            page.get_by_label("管理密钥").fill("browser-test-secret-1234")
            page.get_by_role("button",name="进入管理台").click()
            expect(page.locator("#count")).to_have_text("8")
            expect(page.locator("#demo-banner")).to_be_visible()
            page.screenshot(path=str(artifacts/"admin-desktop.png"),full_page=True)
            page.get_by_role("button", name="本局选曲").click()
            expect(page.locator("#turn-banner")).to_contain_text("第 1 / 3")
            expect(page.locator("#turn-order li")).to_have_text(["第 1 首", "第 2 首", "第 3 首"])

            def choose(query, title):
                box = page.get_by_label("搜索歌名或曲师")
                box.fill(query)
                result = page.locator("#song-results button").filter(
                    has=page.locator("strong", has_text=re.compile("^" + re.escape(title) + "$"))).first
                expect(result).to_be_visible()
                result.click()
                expect(box).to_have_value("")

            choose("HOT LIMIT", "HOT LIMIT")
            expect(page.locator("#turn-banner")).to_contain_text("第 2 / 3")
            expect(page.locator("#slot-list")).to_contain_text("HOT LIMIT")
            expect(page.locator("#slot-list")).to_contain_text("0826")
            choose("ロボット", "ダンスロボットダンス")
            choose("MIRA", "MIRA")
            expect(page.locator("#turn-banner")).to_contain_text("已选满")
            page.get_by_role("button", name="双人 · 4 首").click()
            page.get_by_role("button", name="确认改为双人").click()
            expect(page.locator("#turn-order li")).to_have_text(["玩家 A", "玩家 B", "玩家 A", "玩家 B"])
            expect(page.locator("#turn-banner")).to_contain_text("玩家 A")
            choose("HOT LIMIT", "HOT LIMIT")
            expect(page.locator("#turn-banner")).to_contain_text("玩家 B")
            page.get_by_label("搜索歌名或曲师").fill("ロボット")
            expect(page.locator("#song-results button").first).to_contain_text("选给玩家 B")
            page.screenshot(path=str(artifacts/"songs-desktop.png"), full_page=True)
            page.get_by_role("button", name="排卡总览").click()
            expect(page.locator("#queue-song-list")).to_contain_text("HOT LIMIT")
            page.get_by_role("button",name="移除队首",exact=True).click()
            page.get_by_role("button",name="确认操作",exact=True).click()
            expect(page.locator("#count")).to_have_text("7",timeout=10000)
            page.get_by_role("button",name="操作记录").click()
            expect(page.locator("#history-list")).to_contain_text("已执行",timeout=10000)
            page.get_by_role("button",name="设备连接").click()
            expect(page.locator("#device-details")).to_contain_text("模拟设备")
            page.get_by_role("button",name="排卡总览").click()
            page.set_viewport_size({"width":390,"height":844})
            assert page.evaluate("document.documentElement.scrollWidth <= window.innerWidth")
            page.screenshot(path=str(artifacts/"admin-mobile.png"),full_page=True)
            page.get_by_role("button",name="清空队列",exact=True).click()
            page.get_by_role("button",name="确认操作",exact=True).click()
            expect(page.locator("#confirm-error")).to_contain_text("请输入")
            page.get_by_label("输入“清空”以确认").fill("清空")
            page.get_by_role("button",name="确认操作",exact=True).click()
            expect(page.locator("#count")).to_have_text("0",timeout=10000)
            expect(page.locator("#empty-queue")).to_be_visible()
            expect(page.locator("#remove-head")).to_be_disabled()
            page.get_by_role("button", name="本局选曲").click()
            expect(page.locator("#turn-banner")).to_be_visible()
            assert page.evaluate("document.documentElement.scrollWidth <= window.innerWidth")
            page.screenshot(path=str(artifacts/"songs-mobile.png"), full_page=True)
            assert not errors
            browser.close()
    finally:
        process.terminate()
        process.wait(timeout=10)
